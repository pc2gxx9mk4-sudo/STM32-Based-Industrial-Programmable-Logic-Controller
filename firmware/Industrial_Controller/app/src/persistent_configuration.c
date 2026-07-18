/**
 * @file persistent_configuration.c
 * @brief Implements CRC-protected dual-slot persistent configuration.
 */

#include "persistent_configuration.h"

#include "fram_device.h"

#include <limits.h>
#include <string.h>

#ifndef PERSISTENT_CONFIGURATION_COUNTER_MAX
#define PERSISTENT_CONFIGURATION_COUNTER_MAX UINT32_MAX
#endif

#define PERSISTENT_CONFIGURATION_SLOT_SIZE          256U
#define PERSISTENT_CONFIGURATION_SLOT_A_ADDRESS     0x0000U
#define PERSISTENT_CONFIGURATION_SLOT_B_ADDRESS     0x0100U
#define PERSISTENT_CONFIGURATION_HEADER_LENGTH      24U
#define PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET     24U
#define PERSISTENT_CONFIGURATION_COMMIT_OFFSET      252U
#define PERSISTENT_CONFIGURATION_COMMIT_LENGTH      4U
#define PERSISTENT_CONFIGURATION_MAGIC              0x47464349UL
#define PERSISTENT_CONFIGURATION_MEDIA_VERSION      1U
#define PERSISTENT_CONFIGURATION_VALID_COMMIT        0xA55AC33CUL
#define PERSISTENT_CONFIGURATION_CRC_POLYNOMIAL      0xEDB88320UL
#define PERSISTENT_CONFIGURATION_CRC_INITIAL         0xFFFFFFFFUL
#define PERSISTENT_CONFIGURATION_CRC_FINAL_XOR       0xFFFFFFFFUL
#define PERSISTENT_CONFIGURATION_VERIFY_CHUNK_LENGTH 32U
#define PERSISTENT_CONFIGURATION_SERIAL_HALF_RANGE   0x80000000UL

#define PERSISTENT_CONFIGURATION_MAGIC_OFFSET          0U
#define PERSISTENT_CONFIGURATION_MEDIA_VERSION_OFFSET  4U
#define PERSISTENT_CONFIGURATION_HEADER_LENGTH_OFFSET  6U
#define PERSISTENT_CONFIGURATION_GENERATION_OFFSET     8U
#define PERSISTENT_CONFIGURATION_SCHEMA_OFFSET        12U
#define PERSISTENT_CONFIGURATION_PAYLOAD_LENGTH_OFFSET 14U
#define PERSISTENT_CONFIGURATION_PAYLOAD_CRC_OFFSET   16U
#define PERSISTENT_CONFIGURATION_HEADER_CRC_OFFSET    20U
#define PERSISTENT_CONFIGURATION_HEADER_CRC_INPUT_LENGTH 20U

typedef enum
{
    PERSISTENT_CONFIGURATION_SLOT_STATE_UNCOMMITTED = 0,
    PERSISTENT_CONFIGURATION_SLOT_STATE_VALID,
    PERSISTENT_CONFIGURATION_SLOT_STATE_INVALID,
    PERSISTENT_CONFIGURATION_SLOT_STATE_IO_ERROR
} PersistentConfigurationSlotState;

typedef struct
{
    PersistentConfigurationSlot slot;
    uint16_t base_address;
    PersistentConfigurationSlotState state;
    bool candidate_present;
    uint16_t schema_version;
    uint16_t payload_length;
    uint32_t generation;
    uint32_t payload_crc;
} PersistentConfigurationRecord;

typedef enum
{
    PERSISTENT_CONFIGURATION_SELECT_NONE = 0,
    PERSISTENT_CONFIGURATION_SELECT_RECORD,
    PERSISTENT_CONFIGURATION_SELECT_CONFLICT,
    PERSISTENT_CONFIGURATION_SELECT_IO_ERROR
} PersistentConfigurationSelectionResult;

static PersistentConfigurationSnapshot configuration_snapshot;
static uint8_t load_staging[PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH];

_Static_assert(
    PERSISTENT_CONFIGURATION_HEADER_LENGTH ==
    PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET,
    "Configuration payload must immediately follow the fixed header"
);

_Static_assert(
    (PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET +
     PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH) <=
    PERSISTENT_CONFIGURATION_COMMIT_OFFSET,
    "Configuration payload must not overlap the commit marker"
);

_Static_assert(
    (PERSISTENT_CONFIGURATION_COMMIT_OFFSET +
     PERSISTENT_CONFIGURATION_COMMIT_LENGTH) ==
    PERSISTENT_CONFIGURATION_SLOT_SIZE,
    "Configuration commit marker must end each fixed slot"
);

_Static_assert(
    (PERSISTENT_CONFIGURATION_SLOT_B_ADDRESS +
     PERSISTENT_CONFIGURATION_SLOT_SIZE) <=
    FRAM_DEVICE_CAPACITY_BYTES,
    "Configuration slots must fit the selected F-RAM"
);

static void PersistentConfiguration_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter <
         (uint32_t)PERSISTENT_CONFIGURATION_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static uint16_t PersistentConfiguration_DecodeU16(
    const uint8_t *bytes
)
{
    return (uint16_t)bytes[0] |
           ((uint16_t)bytes[1] << 8U);
}

static uint32_t PersistentConfiguration_DecodeU32(
    const uint8_t *bytes
)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void PersistentConfiguration_EncodeU16(
    uint8_t *bytes,
    uint16_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)(value >> 8U);
}

static void PersistentConfiguration_EncodeU32(
    uint8_t *bytes,
    uint32_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)(value >> 24U);
}

static uint32_t PersistentConfiguration_UpdateCrc32(
    uint32_t crc,
    const uint8_t *data,
    size_t length
)
{
    for (size_t index = 0U; index < length; index++)
    {
        crc ^= (uint32_t)data[index];

        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc =
                    (crc >> 1U) ^
                    PERSISTENT_CONFIGURATION_CRC_POLYNOMIAL;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }

    return crc;
}

uint32_t PersistentConfiguration_CalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    if ((data == NULL) && (length != 0U))
    {
        return 0U;
    }

    uint32_t crc = PERSISTENT_CONFIGURATION_CRC_INITIAL;

    if (length != 0U)
    {
        crc = PersistentConfiguration_UpdateCrc32(
            crc,
            data,
            length
        );
    }

    return crc ^ PERSISTENT_CONFIGURATION_CRC_FINAL_XOR;
}

static bool PersistentConfiguration_ReadPayloadCrc(
    const PersistentConfigurationRecord *record,
    uint32_t *payload_crc
)
{
    uint8_t chunk[PERSISTENT_CONFIGURATION_VERIFY_CHUNK_LENGTH];
    size_t remaining = record->payload_length;
    uint16_t address =
        (uint16_t)(record->base_address +
                   PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET);
    uint32_t crc = PERSISTENT_CONFIGURATION_CRC_INITIAL;

    while (remaining > 0U)
    {
        const size_t chunk_length =
            (remaining > sizeof(chunk)) ?
                sizeof(chunk) :
                remaining;

        if (!FramDevice_Read(
                address,
                chunk,
                chunk_length))
        {
            return false;
        }

        crc = PersistentConfiguration_UpdateCrc32(
            crc,
            chunk,
            chunk_length
        );

        address = (uint16_t)(address + chunk_length);
        remaining -= chunk_length;
    }

    *payload_crc =
        crc ^ PERSISTENT_CONFIGURATION_CRC_FINAL_XOR;
    return true;
}

static PersistentConfigurationSlotState
PersistentConfiguration_ValidateSlot(
    PersistentConfigurationSlot slot,
    uint16_t base_address,
    bool require_commit,
    PersistentConfigurationRecord *record
)
{
    uint8_t header[PERSISTENT_CONFIGURATION_HEADER_LENGTH];
    uint8_t commit_bytes[PERSISTENT_CONFIGURATION_COMMIT_LENGTH];

    memset(record, 0, sizeof(*record));
    record->slot = slot;
    record->base_address = base_address;

    if (!FramDevice_Read(
            base_address,
            header,
            sizeof(header)) ||
        !FramDevice_Read(
            (uint16_t)(base_address +
                       PERSISTENT_CONFIGURATION_COMMIT_OFFSET),
            commit_bytes,
            sizeof(commit_bytes)))
    {
        record->state =
            PERSISTENT_CONFIGURATION_SLOT_STATE_IO_ERROR;
        PersistentConfiguration_Increment(
            &configuration_snapshot.io_failures
        );
        return record->state;
    }

    record->candidate_present =
        PersistentConfiguration_DecodeU32(
            &header[PERSISTENT_CONFIGURATION_MAGIC_OFFSET]) ==
        PERSISTENT_CONFIGURATION_MAGIC;

    const uint32_t commit_marker =
        PersistentConfiguration_DecodeU32(commit_bytes);

    if (require_commit &&
        (commit_marker !=
         PERSISTENT_CONFIGURATION_VALID_COMMIT))
    {
        record->state =
            PERSISTENT_CONFIGURATION_SLOT_STATE_UNCOMMITTED;
        return record->state;
    }

    if (!require_commit && (commit_marker != 0U))
    {
        record->state =
            PERSISTENT_CONFIGURATION_SLOT_STATE_INVALID;
        PersistentConfiguration_Increment(
            &configuration_snapshot.format_failures
        );
        return record->state;
    }

    const uint32_t magic =
        PersistentConfiguration_DecodeU32(
            &header[PERSISTENT_CONFIGURATION_MAGIC_OFFSET]);
    const uint16_t media_version =
        PersistentConfiguration_DecodeU16(
            &header[
                PERSISTENT_CONFIGURATION_MEDIA_VERSION_OFFSET]);
    const uint16_t header_length =
        PersistentConfiguration_DecodeU16(
            &header[
                PERSISTENT_CONFIGURATION_HEADER_LENGTH_OFFSET]);

    record->generation =
        PersistentConfiguration_DecodeU32(
            &header[PERSISTENT_CONFIGURATION_GENERATION_OFFSET]);
    record->schema_version =
        PersistentConfiguration_DecodeU16(
            &header[PERSISTENT_CONFIGURATION_SCHEMA_OFFSET]);
    record->payload_length =
        PersistentConfiguration_DecodeU16(
            &header[
                PERSISTENT_CONFIGURATION_PAYLOAD_LENGTH_OFFSET]);
    record->payload_crc =
        PersistentConfiguration_DecodeU32(
            &header[PERSISTENT_CONFIGURATION_PAYLOAD_CRC_OFFSET]);

    if ((magic != PERSISTENT_CONFIGURATION_MAGIC) ||
        (media_version !=
         PERSISTENT_CONFIGURATION_MEDIA_VERSION) ||
        (header_length !=
         PERSISTENT_CONFIGURATION_HEADER_LENGTH) ||
        (record->schema_version == 0U) ||
        (record->payload_length == 0U) ||
        (record->payload_length >
         PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH))
    {
        record->state =
            PERSISTENT_CONFIGURATION_SLOT_STATE_INVALID;
        PersistentConfiguration_Increment(
            &configuration_snapshot.format_failures
        );
        return record->state;
    }

    const uint32_t expected_header_crc =
        PersistentConfiguration_DecodeU32(
            &header[PERSISTENT_CONFIGURATION_HEADER_CRC_OFFSET]);
    const uint32_t actual_header_crc =
        PersistentConfiguration_CalculateCrc32(
            header,
            PERSISTENT_CONFIGURATION_HEADER_CRC_INPUT_LENGTH
        );

    if (expected_header_crc != actual_header_crc)
    {
        record->state =
            PERSISTENT_CONFIGURATION_SLOT_STATE_INVALID;
        PersistentConfiguration_Increment(
            &configuration_snapshot.crc_failures
        );
        return record->state;
    }

    uint32_t actual_payload_crc = 0U;

    if (!PersistentConfiguration_ReadPayloadCrc(
            record,
            &actual_payload_crc))
    {
        record->state =
            PERSISTENT_CONFIGURATION_SLOT_STATE_IO_ERROR;
        PersistentConfiguration_Increment(
            &configuration_snapshot.io_failures
        );
        return record->state;
    }

    if (record->payload_crc != actual_payload_crc)
    {
        record->state =
            PERSISTENT_CONFIGURATION_SLOT_STATE_INVALID;
        PersistentConfiguration_Increment(
            &configuration_snapshot.crc_failures
        );
        return record->state;
    }

    record->state = PERSISTENT_CONFIGURATION_SLOT_STATE_VALID;
    return record->state;
}

static bool PersistentConfiguration_RecordsMatch(
    const PersistentConfigurationRecord *left,
    const PersistentConfigurationRecord *right,
    bool *match
)
{
    *match = false;

    if ((left->schema_version != right->schema_version) ||
        (left->payload_length != right->payload_length) ||
        (left->payload_crc != right->payload_crc))
    {
        return true;
    }

    uint8_t left_chunk[PERSISTENT_CONFIGURATION_VERIFY_CHUNK_LENGTH];
    uint8_t right_chunk[PERSISTENT_CONFIGURATION_VERIFY_CHUNK_LENGTH];
    size_t remaining = left->payload_length;
    uint16_t left_address =
        (uint16_t)(left->base_address +
                   PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET);
    uint16_t right_address =
        (uint16_t)(right->base_address +
                   PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET);

    while (remaining > 0U)
    {
        const size_t chunk_length =
            (remaining > sizeof(left_chunk)) ?
                sizeof(left_chunk) :
                remaining;

        if (!FramDevice_Read(
                left_address,
                left_chunk,
                chunk_length) ||
            !FramDevice_Read(
                right_address,
                right_chunk,
                chunk_length))
        {
            PersistentConfiguration_Increment(
                &configuration_snapshot.io_failures
            );
            return false;
        }

        if (memcmp(
                left_chunk,
                right_chunk,
                chunk_length) != 0)
        {
            return true;
        }

        left_address =
            (uint16_t)(left_address + chunk_length);
        right_address =
            (uint16_t)(right_address + chunk_length);
        remaining -= chunk_length;
    }

    *match = true;
    return true;
}

static PersistentConfigurationSelectionResult
PersistentConfiguration_Select(
    const PersistentConfigurationRecord *slot_a,
    const PersistentConfigurationRecord *slot_b,
    const PersistentConfigurationRecord **selected
)
{
    *selected = NULL;

    if ((slot_a->state ==
         PERSISTENT_CONFIGURATION_SLOT_STATE_IO_ERROR) ||
        (slot_b->state ==
         PERSISTENT_CONFIGURATION_SLOT_STATE_IO_ERROR))
    {
        return PERSISTENT_CONFIGURATION_SELECT_IO_ERROR;
    }

    const bool slot_a_valid =
        slot_a->state ==
        PERSISTENT_CONFIGURATION_SLOT_STATE_VALID;
    const bool slot_b_valid =
        slot_b->state ==
        PERSISTENT_CONFIGURATION_SLOT_STATE_VALID;

    if (!slot_a_valid && !slot_b_valid)
    {
        return PERSISTENT_CONFIGURATION_SELECT_NONE;
    }

    if (slot_a_valid && !slot_b_valid)
    {
        *selected = slot_a;
        return PERSISTENT_CONFIGURATION_SELECT_RECORD;
    }

    if (!slot_a_valid && slot_b_valid)
    {
        *selected = slot_b;
        return PERSISTENT_CONFIGURATION_SELECT_RECORD;
    }

    const uint32_t generation_difference =
        slot_a->generation - slot_b->generation;

    if (generation_difference == 0U)
    {
        bool records_match = false;

        if (!PersistentConfiguration_RecordsMatch(
                slot_a,
                slot_b,
                &records_match))
        {
            return PERSISTENT_CONFIGURATION_SELECT_IO_ERROR;
        }

        if (!records_match)
        {
            return PERSISTENT_CONFIGURATION_SELECT_CONFLICT;
        }

        *selected = slot_a;
        return PERSISTENT_CONFIGURATION_SELECT_RECORD;
    }

    if (generation_difference ==
        PERSISTENT_CONFIGURATION_SERIAL_HALF_RANGE)
    {
        return PERSISTENT_CONFIGURATION_SELECT_CONFLICT;
    }

    *selected =
        (generation_difference <
         PERSISTENT_CONFIGURATION_SERIAL_HALF_RANGE) ?
            slot_a :
            slot_b;
    return PERSISTENT_CONFIGURATION_SELECT_RECORD;
}

static PersistentConfigurationSelectionResult
PersistentConfiguration_Scan(
    PersistentConfigurationRecord *slot_a,
    PersistentConfigurationRecord *slot_b,
    const PersistentConfigurationRecord **selected
)
{
    (void)PersistentConfiguration_ValidateSlot(
        PERSISTENT_CONFIGURATION_SLOT_A,
        PERSISTENT_CONFIGURATION_SLOT_A_ADDRESS,
        true,
        slot_a
    );
    (void)PersistentConfiguration_ValidateSlot(
        PERSISTENT_CONFIGURATION_SLOT_B,
        PERSISTENT_CONFIGURATION_SLOT_B_ADDRESS,
        true,
        slot_b
    );

    configuration_snapshot.slot_a_valid =
        slot_a->state ==
        PERSISTENT_CONFIGURATION_SLOT_STATE_VALID;
    configuration_snapshot.slot_b_valid =
        slot_b->state ==
        PERSISTENT_CONFIGURATION_SLOT_STATE_VALID;

    const PersistentConfigurationSelectionResult result =
        PersistentConfiguration_Select(
            slot_a,
            slot_b,
            selected
        );

    configuration_snapshot.active_slot =
        PERSISTENT_CONFIGURATION_SLOT_NONE;
    configuration_snapshot.active_schema_version = 0U;
    configuration_snapshot.active_payload_length = 0U;
    configuration_snapshot.active_generation = 0U;

    if ((result ==
         PERSISTENT_CONFIGURATION_SELECT_RECORD) &&
        (*selected != NULL))
    {
        configuration_snapshot.active_slot =
            (*selected)->slot;
        configuration_snapshot.active_schema_version =
            (*selected)->schema_version;
        configuration_snapshot.active_payload_length =
            (*selected)->payload_length;
        configuration_snapshot.active_generation =
            (*selected)->generation;
    }

    return result;
}

bool PersistentConfiguration_Init(void)
{
    memset(
        &configuration_snapshot,
        0,
        sizeof(configuration_snapshot)
    );
    memset(load_staging, 0, sizeof(load_staging));
    configuration_snapshot.initialized = true;

    FramDeviceSnapshot device_snapshot;

    if (!FramDevice_GetSnapshot(&device_snapshot) ||
        !device_snapshot.ready)
    {
        return false;
    }

    configuration_snapshot.ready = true;

    PersistentConfigurationRecord slot_a;
    PersistentConfigurationRecord slot_b;
    const PersistentConfigurationRecord *selected = NULL;

    const PersistentConfigurationSelectionResult result =
        PersistentConfiguration_Scan(
            &slot_a,
            &slot_b,
            &selected
        );

    return result != PERSISTENT_CONFIGURATION_SELECT_IO_ERROR;
}

static bool PersistentConfiguration_ReadSelectedPayload(
    const PersistentConfigurationRecord *selected
)
{
    PersistentConfigurationRecord revalidated;

    if (PersistentConfiguration_ValidateSlot(
            selected->slot,
            selected->base_address,
            true,
            &revalidated) !=
        PERSISTENT_CONFIGURATION_SLOT_STATE_VALID)
    {
        return false;
    }

    if ((revalidated.generation != selected->generation) ||
        (revalidated.schema_version != selected->schema_version) ||
        (revalidated.payload_length != selected->payload_length) ||
        (revalidated.payload_crc != selected->payload_crc))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.verification_failures
        );
        return false;
    }

    if (!FramDevice_Read(
            (uint16_t)(selected->base_address +
                       PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET),
            load_staging,
            selected->payload_length))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.io_failures
        );
        return false;
    }

    if (PersistentConfiguration_CalculateCrc32(
            load_staging,
            selected->payload_length) !=
        selected->payload_crc)
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.verification_failures
        );
        return false;
    }

    return true;
}

PersistentConfigurationLoadResult PersistentConfiguration_Load(
    uint16_t expected_schema_version,
    uint8_t *payload,
    size_t payload_capacity,
    size_t *payload_length
)
{
    PersistentConfiguration_Increment(
        &configuration_snapshot.load_attempts
    );

    if (!configuration_snapshot.initialized ||
        !configuration_snapshot.ready)
    {
        return PERSISTENT_CONFIGURATION_LOAD_NOT_READY;
    }

    if ((expected_schema_version == 0U) ||
        (payload == NULL) ||
        (payload_length == NULL))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.invalid_argument_failures
        );
        return PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT;
    }

    PersistentConfigurationRecord slot_a;
    PersistentConfigurationRecord slot_b;
    const PersistentConfigurationRecord *selected = NULL;

    const PersistentConfigurationSelectionResult selection =
        PersistentConfiguration_Scan(
            &slot_a,
            &slot_b,
            &selected
        );

    if (selection == PERSISTENT_CONFIGURATION_SELECT_IO_ERROR)
    {
        return PERSISTENT_CONFIGURATION_LOAD_IO_ERROR;
    }

    if (selection == PERSISTENT_CONFIGURATION_SELECT_CONFLICT)
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.conflicts
        );
        return PERSISTENT_CONFIGURATION_LOAD_CONFLICT;
    }

    if ((selection == PERSISTENT_CONFIGURATION_SELECT_NONE) ||
        (selected == NULL))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.not_found_results
        );
        return PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND;
    }

    if (selected->schema_version != expected_schema_version)
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.schema_mismatches
        );
        return PERSISTENT_CONFIGURATION_LOAD_SCHEMA_MISMATCH;
    }

    if (payload_capacity < selected->payload_length)
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.capacity_failures
        );
        return PERSISTENT_CONFIGURATION_LOAD_BUFFER_TOO_SMALL;
    }

    if (!PersistentConfiguration_ReadSelectedPayload(selected))
    {
        return PERSISTENT_CONFIGURATION_LOAD_IO_ERROR;
    }

    memcpy(payload, load_staging, selected->payload_length);
    *payload_length = selected->payload_length;

    PersistentConfiguration_Increment(
        &configuration_snapshot.successful_loads
    );

    const PersistentConfigurationRecord *other =
        (selected->slot == PERSISTENT_CONFIGURATION_SLOT_A) ?
            &slot_b :
            &slot_a;

    if ((other->state ==
         PERSISTENT_CONFIGURATION_SLOT_STATE_INVALID) ||
        ((other->state ==
          PERSISTENT_CONFIGURATION_SLOT_STATE_UNCOMMITTED) &&
         other->candidate_present))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.recovery_loads
        );
        return PERSISTENT_CONFIGURATION_LOAD_RECOVERED;
    }

    return PERSISTENT_CONFIGURATION_LOAD_LOADED;
}

static void PersistentConfiguration_BuildHeader(
    uint8_t *header,
    uint16_t schema_version,
    uint16_t payload_length,
    uint32_t generation,
    uint32_t payload_crc
)
{
    memset(header, 0, PERSISTENT_CONFIGURATION_HEADER_LENGTH);

    PersistentConfiguration_EncodeU32(
        &header[PERSISTENT_CONFIGURATION_MAGIC_OFFSET],
        PERSISTENT_CONFIGURATION_MAGIC
    );
    PersistentConfiguration_EncodeU16(
        &header[PERSISTENT_CONFIGURATION_MEDIA_VERSION_OFFSET],
        PERSISTENT_CONFIGURATION_MEDIA_VERSION
    );
    PersistentConfiguration_EncodeU16(
        &header[PERSISTENT_CONFIGURATION_HEADER_LENGTH_OFFSET],
        PERSISTENT_CONFIGURATION_HEADER_LENGTH
    );
    PersistentConfiguration_EncodeU32(
        &header[PERSISTENT_CONFIGURATION_GENERATION_OFFSET],
        generation
    );
    PersistentConfiguration_EncodeU16(
        &header[PERSISTENT_CONFIGURATION_SCHEMA_OFFSET],
        schema_version
    );
    PersistentConfiguration_EncodeU16(
        &header[PERSISTENT_CONFIGURATION_PAYLOAD_LENGTH_OFFSET],
        payload_length
    );
    PersistentConfiguration_EncodeU32(
        &header[PERSISTENT_CONFIGURATION_PAYLOAD_CRC_OFFSET],
        payload_crc
    );

    const uint32_t header_crc =
        PersistentConfiguration_CalculateCrc32(
            header,
            PERSISTENT_CONFIGURATION_HEADER_CRC_INPUT_LENGTH
        );

    PersistentConfiguration_EncodeU32(
        &header[PERSISTENT_CONFIGURATION_HEADER_CRC_OFFSET],
        header_crc
    );
}

static bool PersistentConfiguration_SelectedMatchesPayload(
    const PersistentConfigurationRecord *selected,
    uint16_t schema_version,
    const uint8_t *payload,
    size_t payload_length,
    bool *match
)
{
    *match = false;

    if ((selected == NULL) ||
        (selected->schema_version != schema_version) ||
        ((size_t)selected->payload_length != payload_length))
    {
        return true;
    }

    if (!PersistentConfiguration_ReadSelectedPayload(selected))
    {
        return false;
    }

    *match =
        memcmp(
            load_staging,
            payload,
            payload_length) == 0;
    return true;
}

PersistentConfigurationStoreResult PersistentConfiguration_Store(
    uint16_t schema_version,
    const uint8_t *payload,
    size_t payload_length
)
{
    PersistentConfiguration_Increment(
        &configuration_snapshot.store_attempts
    );

    if (!configuration_snapshot.initialized ||
        !configuration_snapshot.ready)
    {
        return PERSISTENT_CONFIGURATION_STORE_NOT_READY;
    }

    if ((schema_version == 0U) ||
        (payload == NULL) ||
        (payload_length == 0U) ||
        (payload_length >
         PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.invalid_argument_failures
        );
        return PERSISTENT_CONFIGURATION_STORE_INVALID_ARGUMENT;
    }

    PersistentConfigurationRecord slot_a;
    PersistentConfigurationRecord slot_b;
    const PersistentConfigurationRecord *selected = NULL;

    const PersistentConfigurationSelectionResult selection =
        PersistentConfiguration_Scan(
            &slot_a,
            &slot_b,
            &selected
        );

    if (selection == PERSISTENT_CONFIGURATION_SELECT_IO_ERROR)
    {
        return PERSISTENT_CONFIGURATION_STORE_IO_ERROR;
    }

    if (selection == PERSISTENT_CONFIGURATION_SELECT_CONFLICT)
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.conflicts
        );
        return PERSISTENT_CONFIGURATION_STORE_CONFLICT;
    }

    bool payload_matches = false;

    if (!PersistentConfiguration_SelectedMatchesPayload(
            selected,
            schema_version,
            payload,
            payload_length,
            &payload_matches))
    {
        return PERSISTENT_CONFIGURATION_STORE_IO_ERROR;
    }

    if (payload_matches)
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.unchanged_stores
        );
        return PERSISTENT_CONFIGURATION_STORE_UNCHANGED;
    }

    const PersistentConfigurationSlot target_slot =
        (selected == NULL) ?
            PERSISTENT_CONFIGURATION_SLOT_A :
        (selected->slot == PERSISTENT_CONFIGURATION_SLOT_A) ?
            PERSISTENT_CONFIGURATION_SLOT_B :
            PERSISTENT_CONFIGURATION_SLOT_A;
    const uint16_t target_address =
        (target_slot == PERSISTENT_CONFIGURATION_SLOT_A) ?
            PERSISTENT_CONFIGURATION_SLOT_A_ADDRESS :
            PERSISTENT_CONFIGURATION_SLOT_B_ADDRESS;
    const uint32_t next_generation =
        (selected == NULL) ?
            1U :
            selected->generation + 1U;
    const uint32_t payload_crc =
        PersistentConfiguration_CalculateCrc32(
            payload,
            payload_length
        );

    uint8_t header[PERSISTENT_CONFIGURATION_HEADER_LENGTH];
    uint8_t commit_bytes[PERSISTENT_CONFIGURATION_COMMIT_LENGTH];

    PersistentConfiguration_BuildHeader(
        header,
        schema_version,
        (uint16_t)payload_length,
        next_generation,
        payload_crc
    );
    memset(commit_bytes, 0, sizeof(commit_bytes));

    if (!FramDevice_Write(
            (uint16_t)(target_address +
                       PERSISTENT_CONFIGURATION_COMMIT_OFFSET),
            commit_bytes,
            sizeof(commit_bytes)) ||
        !FramDevice_Write(
            target_address,
            header,
            sizeof(header)) ||
        !FramDevice_Write(
            (uint16_t)(target_address +
                       PERSISTENT_CONFIGURATION_PAYLOAD_OFFSET),
            payload,
            payload_length))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.io_failures
        );
        return PERSISTENT_CONFIGURATION_STORE_IO_ERROR;
    }

    PersistentConfigurationRecord verified;

    if (PersistentConfiguration_ValidateSlot(
            target_slot,
            target_address,
            false,
            &verified) !=
        PERSISTENT_CONFIGURATION_SLOT_STATE_VALID)
    {
        if (verified.state ==
            PERSISTENT_CONFIGURATION_SLOT_STATE_IO_ERROR)
        {
            return PERSISTENT_CONFIGURATION_STORE_IO_ERROR;
        }

        PersistentConfiguration_Increment(
            &configuration_snapshot.verification_failures
        );
        return PERSISTENT_CONFIGURATION_STORE_VERIFICATION_FAILED;
    }

    PersistentConfiguration_EncodeU32(
        commit_bytes,
        PERSISTENT_CONFIGURATION_VALID_COMMIT
    );

    if (!FramDevice_Write(
            (uint16_t)(target_address +
                       PERSISTENT_CONFIGURATION_COMMIT_OFFSET),
            commit_bytes,
            sizeof(commit_bytes)))
    {
        PersistentConfiguration_Increment(
            &configuration_snapshot.io_failures
        );
        return PERSISTENT_CONFIGURATION_STORE_IO_ERROR;
    }

    if (PersistentConfiguration_ValidateSlot(
            target_slot,
            target_address,
            true,
            &verified) !=
        PERSISTENT_CONFIGURATION_SLOT_STATE_VALID)
    {
        if (verified.state ==
            PERSISTENT_CONFIGURATION_SLOT_STATE_IO_ERROR)
        {
            return PERSISTENT_CONFIGURATION_STORE_IO_ERROR;
        }

        PersistentConfiguration_Increment(
            &configuration_snapshot.verification_failures
        );
        return PERSISTENT_CONFIGURATION_STORE_VERIFICATION_FAILED;
    }

    if (target_slot == PERSISTENT_CONFIGURATION_SLOT_A)
    {
        configuration_snapshot.slot_a_valid = true;
    }
    else
    {
        configuration_snapshot.slot_b_valid = true;
    }

    configuration_snapshot.active_slot = target_slot;
    configuration_snapshot.active_schema_version = schema_version;
    configuration_snapshot.active_payload_length =
        (uint16_t)payload_length;
    configuration_snapshot.active_generation = next_generation;

    PersistentConfiguration_Increment(
        &configuration_snapshot.successful_stores
    );
    return PERSISTENT_CONFIGURATION_STORE_STORED;
}

bool PersistentConfiguration_GetSnapshot(
    PersistentConfigurationSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = configuration_snapshot;
    return true;
}

const char *PersistentConfiguration_SlotToString(
    PersistentConfigurationSlot slot
)
{
    switch (slot)
    {
        case PERSISTENT_CONFIGURATION_SLOT_A:
            return "A";

        case PERSISTENT_CONFIGURATION_SLOT_B:
            return "B";

        case PERSISTENT_CONFIGURATION_SLOT_NONE:
        default:
            return "NONE";
    }
}
