/**
 * @file boot_metadata_store.c
 * @brief Implements the redundant commit-last F-RAM boot journal.
 */

#include "boot_metadata_store.h"

#include "boot_policy.h"
#include "fram_device.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifndef BOOT_METADATA_STORE_COUNTER_MAX
#define BOOT_METADATA_STORE_COUNTER_MAX UINT32_MAX
#endif

#define BOOT_METADATA_FORMAT_VERSION 1U
#define BOOT_METADATA_RECORD_BODY_LENGTH 124U
#define BOOT_METADATA_CRC_INPUT_LENGTH 120U
#define BOOT_METADATA_CRC_OFFSET 120U
#define BOOT_METADATA_COMMIT_OFFSET 124U
#define BOOT_METADATA_SERIAL_HALF_RANGE 0x80000000UL
#define BOOT_METADATA_CRC_INITIAL 0xFFFFFFFFUL

#define BOOT_METADATA_MAGIC_OFFSET 0U
#define BOOT_METADATA_FORMAT_OFFSET 4U
#define BOOT_METADATA_LENGTH_OFFSET 6U
#define BOOT_METADATA_GENERATION_OFFSET 8U
#define BOOT_METADATA_STATE_OFFSET 12U
#define BOOT_METADATA_ATTEMPTS_OFFSET 13U
#define BOOT_METADATA_ATTEMPT_LIMIT_OFFSET 14U
#define BOOT_METADATA_FLAGS_OFFSET 15U
#define BOOT_METADATA_SLOT_OFFSET 16U
#define BOOT_METADATA_RESERVED_OFFSET 17U
#define BOOT_METADATA_TARGET_OFFSET 20U
#define BOOT_METADATA_CONFIRMED_VERSION_OFFSET 24U
#define BOOT_METADATA_ACTIVE_VERSION_OFFSET 28U
#define BOOT_METADATA_CANDIDATE_GENERATION_OFFSET 32U
#define BOOT_METADATA_CANDIDATE_VERSION_OFFSET 36U
#define BOOT_METADATA_CONFIRMED_LENGTH_OFFSET 40U
#define BOOT_METADATA_CONFIRMED_CRC_OFFSET 44U
#define BOOT_METADATA_CONFIRMED_SHA_OFFSET 48U
#define BOOT_METADATA_CANDIDATE_LENGTH_OFFSET 80U
#define BOOT_METADATA_CANDIDATE_CRC_OFFSET 84U
#define BOOT_METADATA_CANDIDATE_SHA_OFFSET 88U

#define BOOT_METADATA_RECOVERY_FLAG 0x01U

typedef enum
{
    BOOT_METADATA_RECORD_EMPTY = 0,
    BOOT_METADATA_RECORD_UNCOMMITTED,
    BOOT_METADATA_RECORD_VALID,
    BOOT_METADATA_RECORD_FORMAT_ERROR,
    BOOT_METADATA_RECORD_SEMANTIC_ERROR,
    BOOT_METADATA_RECORD_CRC_ERROR
} BootMetadataRecordState;

static const uint8_t boot_metadata_magic[4] =
{
    'B', 'M', 'T', '1'
};

static const uint8_t boot_metadata_commit[4] =
{
    'C', 'M', 'I', 'T'
};

static const uint8_t invalid_commit[4] =
{
    0U, 0U, 0U, 0U
};

static BootMetadataStoreSnapshot store_snapshot;
static BootMetadata cached_metadata;
static uint8_t scan_records
    [BOOT_METADATA_STORE_RECORD_COUNT]
    [BOOT_METADATA_STORE_RECORD_LENGTH];
static BootMetadata scan_metadata[BOOT_METADATA_STORE_RECORD_COUNT];
static uint32_t scan_generation[BOOT_METADATA_STORE_RECORD_COUNT];
static bool scan_valid[BOOT_METADATA_STORE_RECORD_COUNT];
static uint8_t encoded_record[BOOT_METADATA_STORE_RECORD_LENGTH];
static uint8_t verification_buffer[BOOT_METADATA_RECORD_BODY_LENGTH];

_Static_assert(
    BOOT_METADATA_RECORD_BODY_LENGTH == BOOT_METADATA_COMMIT_OFFSET,
    "Boot metadata body must end at the commit marker"
);

_Static_assert(
    BOOT_METADATA_CRC_OFFSET + sizeof(uint32_t) ==
        BOOT_METADATA_RECORD_BODY_LENGTH,
    "Boot metadata CRC must end the record body"
);

_Static_assert(
    BOOT_METADATA_CANDIDATE_SHA_OFFSET +
        BOOT_IMAGE_SHA256_LENGTH ==
        BOOT_METADATA_CRC_OFFSET,
    "Boot metadata candidate digest must end at the CRC"
);

_Static_assert(
    BOOT_METADATA_STORE_BASE_ADDRESS +
        (BOOT_METADATA_STORE_RECORD_COUNT *
         BOOT_METADATA_STORE_RECORD_LENGTH) <=
        FRAM_DEVICE_CAPACITY_BYTES,
    "Boot metadata journal must fit the selected F-RAM"
);

static void BootMetadataStore_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)BOOT_METADATA_STORE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void BootMetadataStore_Add(uint32_t *counter, size_t value)
{
    const uint32_t maximum =
        (uint32_t)BOOT_METADATA_STORE_COUNTER_MAX;

    if ((counter == NULL) || (*counter >= maximum))
    {
        return;
    }
    if ((value > (size_t)maximum) ||
        ((uint32_t)value > (maximum - *counter)))
    {
        *counter = maximum;
    }
    else
    {
        *counter += (uint32_t)value;
    }
}

static uint16_t BootMetadataStore_ReadU16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] |
           ((uint16_t)bytes[1] << 8U);
}

static uint32_t BootMetadataStore_ReadU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void BootMetadataStore_WriteU16(
    uint8_t *bytes,
    uint16_t value
)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void BootMetadataStore_WriteU32(
    uint8_t *bytes,
    uint32_t value
)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static uint32_t BootMetadataStore_CalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    uint32_t crc = BOOT_METADATA_CRC_INITIAL;

    for (size_t index = 0U; index < length; index++)
    {
        crc ^= data[index];
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            const uint32_t mask =
                (uint32_t)(0U - (crc & 1U));
            crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
        }
    }

    return crc ^ BOOT_METADATA_CRC_INITIAL;
}

static bool BootMetadataStore_IsUniform(
    const uint8_t *data,
    size_t length,
    uint8_t value
)
{
    uint8_t difference = 0U;

    for (size_t index = 0U; index < length; index++)
    {
        difference |= (uint8_t)(data[index] ^ value);
    }

    return difference == 0U;
}

static uint16_t BootMetadataStore_RecordAddress(uint8_t index)
{
    return (uint16_t)(
        BOOT_METADATA_STORE_BASE_ADDRESS +
        ((uint16_t)index * BOOT_METADATA_STORE_RECORD_LENGTH)
    );
}

static bool BootMetadataStore_Read(
    uint16_t address,
    uint8_t *data,
    size_t length
)
{
    BootMetadataStore_Increment(&store_snapshot.read_operations);
    if (!FramDevice_Read(address, data, length))
    {
        BootMetadataStore_Increment(&store_snapshot.io_failures);
        return false;
    }
    BootMetadataStore_Add(&store_snapshot.bytes_read, length);
    return true;
}

static bool BootMetadataStore_Write(
    uint16_t address,
    const uint8_t *data,
    size_t length
)
{
    BootMetadataStore_Increment(&store_snapshot.write_operations);
    if (!FramDevice_Write(address, data, length))
    {
        BootMetadataStore_Increment(&store_snapshot.io_failures);
        return false;
    }
    BootMetadataStore_Add(&store_snapshot.bytes_written, length);
    return true;
}

static void BootMetadataStore_DecodeIdentity(
    const uint8_t *record,
    BootMetadata *metadata
)
{
    const uint32_t product_id =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_TARGET_OFFSET]
        );

    metadata->confirmed_image.product_id = product_id;
    metadata->confirmed_image.release_counter =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CONFIRMED_VERSION_OFFSET]
        );
    metadata->confirmed_image.image_length =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CONFIRMED_LENGTH_OFFSET]
        );
    metadata->confirmed_image.image_crc32 =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CONFIRMED_CRC_OFFSET]
        );
    memcpy(metadata->confirmed_image.image_sha256,
           &record[BOOT_METADATA_CONFIRMED_SHA_OFFSET],
           BOOT_IMAGE_SHA256_LENGTH);

    metadata->candidate_image.release_counter =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CANDIDATE_VERSION_OFFSET]
        );
    metadata->candidate_image.image_length =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CANDIDATE_LENGTH_OFFSET]
        );
    metadata->candidate_image.image_crc32 =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CANDIDATE_CRC_OFFSET]
        );
    memcpy(metadata->candidate_image.image_sha256,
           &record[BOOT_METADATA_CANDIDATE_SHA_OFFSET],
           BOOT_IMAGE_SHA256_LENGTH);

    if ((metadata->candidate_slot != BOOT_CANDIDATE_SLOT_NONE) ||
        (metadata->candidate_image.release_counter != 0U) ||
        (metadata->candidate_image.image_length != 0U) ||
        (metadata->candidate_image.image_crc32 != 0U) ||
        !BootMetadataStore_IsUniform(
            metadata->candidate_image.image_sha256,
            BOOT_IMAGE_SHA256_LENGTH,
            0U))
    {
        metadata->candidate_image.product_id = product_id;
    }
}

static BootMetadataRecordState BootMetadataStore_DecodeRecord(
    const uint8_t *record,
    BootMetadata *metadata,
    uint32_t *generation
)
{
    if (BootMetadataStore_IsUniform(
            record,
            BOOT_METADATA_STORE_RECORD_LENGTH,
            0xFFU))
    {
        return BOOT_METADATA_RECORD_EMPTY;
    }

    if (memcmp(&record[BOOT_METADATA_COMMIT_OFFSET],
               boot_metadata_commit,
               sizeof(boot_metadata_commit)) != 0)
    {
        return BOOT_METADATA_RECORD_UNCOMMITTED;
    }

    if ((memcmp(&record[BOOT_METADATA_MAGIC_OFFSET],
                boot_metadata_magic,
                sizeof(boot_metadata_magic)) != 0) ||
        (BootMetadataStore_ReadU16(
             &record[BOOT_METADATA_FORMAT_OFFSET]) !=
         BOOT_METADATA_FORMAT_VERSION) ||
        (BootMetadataStore_ReadU16(
             &record[BOOT_METADATA_LENGTH_OFFSET]) !=
         BOOT_METADATA_STORE_RECORD_LENGTH) ||
        (record[BOOT_METADATA_ATTEMPT_LIMIT_OFFSET] !=
         BOOT_POLICY_TRIAL_ATTEMPT_LIMIT) ||
        ((record[BOOT_METADATA_FLAGS_OFFSET] &
          (uint8_t)~BOOT_METADATA_RECOVERY_FLAG) != 0U) ||
        !BootMetadataStore_IsUniform(
            &record[BOOT_METADATA_RESERVED_OFFSET],
            3U,
            0U))
    {
        return BOOT_METADATA_RECORD_FORMAT_ERROR;
    }

    if (BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CRC_OFFSET]) !=
        BootMetadataStore_CalculateCrc32(
            record,
            BOOT_METADATA_CRC_INPUT_LENGTH))
    {
        return BOOT_METADATA_RECORD_CRC_ERROR;
    }

    BootMetadata decoded;
    memset(&decoded, 0, sizeof(decoded));
    decoded.state =
        (BootMetadataState)record[BOOT_METADATA_STATE_OFFSET];
    decoded.trial_attempts =
        record[BOOT_METADATA_ATTEMPTS_OFFSET];
    decoded.recovery_available =
        (record[BOOT_METADATA_FLAGS_OFFSET] &
         BOOT_METADATA_RECOVERY_FLAG) != 0U;
    decoded.candidate_slot =
        (BootCandidateSlot)record[BOOT_METADATA_SLOT_OFFSET];
    decoded.active_release_counter =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_ACTIVE_VERSION_OFFSET]
        );
    decoded.candidate_generation =
        BootMetadataStore_ReadU32(
            &record[BOOT_METADATA_CANDIDATE_GENERATION_OFFSET]
        );
    BootMetadataStore_DecodeIdentity(record, &decoded);

    if (!BootPolicy_MetadataIsValid(&decoded))
    {
        return BOOT_METADATA_RECORD_SEMANTIC_ERROR;
    }

    *metadata = decoded;
    *generation = BootMetadataStore_ReadU32(
        &record[BOOT_METADATA_GENERATION_OFFSET]
    );
    return BOOT_METADATA_RECORD_VALID;
}

static void BootMetadataStore_EncodeRecord(
    const BootMetadata *metadata,
    uint32_t generation,
    uint8_t *record
)
{
    memset(record, 0, BOOT_METADATA_STORE_RECORD_LENGTH);
    memcpy(&record[BOOT_METADATA_MAGIC_OFFSET],
           boot_metadata_magic,
           sizeof(boot_metadata_magic));
    BootMetadataStore_WriteU16(
        &record[BOOT_METADATA_FORMAT_OFFSET],
        BOOT_METADATA_FORMAT_VERSION
    );
    BootMetadataStore_WriteU16(
        &record[BOOT_METADATA_LENGTH_OFFSET],
        BOOT_METADATA_STORE_RECORD_LENGTH
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_GENERATION_OFFSET],
        generation
    );
    record[BOOT_METADATA_STATE_OFFSET] = (uint8_t)metadata->state;
    record[BOOT_METADATA_ATTEMPTS_OFFSET] = metadata->trial_attempts;
    record[BOOT_METADATA_ATTEMPT_LIMIT_OFFSET] =
        BOOT_POLICY_TRIAL_ATTEMPT_LIMIT;
    record[BOOT_METADATA_FLAGS_OFFSET] =
        metadata->recovery_available ? BOOT_METADATA_RECOVERY_FLAG : 0U;
    record[BOOT_METADATA_SLOT_OFFSET] =
        (uint8_t)metadata->candidate_slot;
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_TARGET_OFFSET],
        metadata->confirmed_image.product_id
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CONFIRMED_VERSION_OFFSET],
        metadata->confirmed_image.release_counter
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_ACTIVE_VERSION_OFFSET],
        metadata->active_release_counter
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CANDIDATE_GENERATION_OFFSET],
        metadata->candidate_generation
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CANDIDATE_VERSION_OFFSET],
        metadata->candidate_image.release_counter
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CONFIRMED_LENGTH_OFFSET],
        metadata->confirmed_image.image_length
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CONFIRMED_CRC_OFFSET],
        metadata->confirmed_image.image_crc32
    );
    memcpy(&record[BOOT_METADATA_CONFIRMED_SHA_OFFSET],
           metadata->confirmed_image.image_sha256,
           BOOT_IMAGE_SHA256_LENGTH);
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CANDIDATE_LENGTH_OFFSET],
        metadata->candidate_image.image_length
    );
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CANDIDATE_CRC_OFFSET],
        metadata->candidate_image.image_crc32
    );
    memcpy(&record[BOOT_METADATA_CANDIDATE_SHA_OFFSET],
           metadata->candidate_image.image_sha256,
           BOOT_IMAGE_SHA256_LENGTH);
    BootMetadataStore_WriteU32(
        &record[BOOT_METADATA_CRC_OFFSET],
        BootMetadataStore_CalculateCrc32(
            record,
            BOOT_METADATA_CRC_INPUT_LENGTH)
    );
    memcpy(&record[BOOT_METADATA_COMMIT_OFFSET],
           boot_metadata_commit,
           sizeof(boot_metadata_commit));
}

static bool BootMetadataStore_ResolveNewest(uint8_t *newest_index)
{
    uint8_t selected = UINT8_MAX;

    for (uint8_t left = 0U;
         left < BOOT_METADATA_STORE_RECORD_COUNT;
         left++)
    {
        if (!scan_valid[left])
        {
            continue;
        }

        bool newer_than_all = true;
        for (uint8_t right = 0U;
             right < BOOT_METADATA_STORE_RECORD_COUNT;
             right++)
        {
            if (!scan_valid[right] || (left == right))
            {
                continue;
            }

            const uint32_t difference =
                scan_generation[left] - scan_generation[right];
            if (difference == 0U)
            {
                if (memcmp(scan_records[left],
                           scan_records[right],
                           BOOT_METADATA_STORE_RECORD_LENGTH) != 0)
                {
                    return false;
                }
            }
            else if (difference == BOOT_METADATA_SERIAL_HALF_RANGE)
            {
                return false;
            }
            else if (difference > BOOT_METADATA_SERIAL_HALF_RANGE)
            {
                newer_than_all = false;
            }
        }

        if (newer_than_all && (selected == UINT8_MAX))
        {
            selected = left;
        }
        else if (newer_than_all &&
                 (scan_generation[selected] != scan_generation[left]))
        {
            return false;
        }
    }

    if (selected == UINT8_MAX)
    {
        return false;
    }

    *newest_index = selected;
    return true;
}

bool BootMetadataStore_Init(void)
{
    const uint32_t prior_initialization_attempts =
        store_snapshot.initialization_attempts;
    FramDeviceSnapshot fram_snapshot;

    memset(&store_snapshot, 0, sizeof(store_snapshot));
    memset(&cached_metadata, 0, sizeof(cached_metadata));
    memset(scan_records, 0, sizeof(scan_records));
    memset(scan_metadata, 0, sizeof(scan_metadata));
    memset(scan_generation, 0, sizeof(scan_generation));
    memset(scan_valid, 0, sizeof(scan_valid));
    store_snapshot.initialized = true;
    store_snapshot.active_record_index = UINT8_MAX;
    store_snapshot.initialization_attempts =
        prior_initialization_attempts;
    BootMetadataStore_Increment(
        &store_snapshot.initialization_attempts
    );

    if (!FramDevice_GetSnapshot(&fram_snapshot) || !fram_snapshot.ready)
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_NOT_READY;
        return false;
    }

    uint32_t nonempty_invalid_records = 0U;
    for (uint8_t index = 0U;
         index < BOOT_METADATA_STORE_RECORD_COUNT;
         index++)
    {
        if (!BootMetadataStore_Read(
                BootMetadataStore_RecordAddress(index),
                scan_records[index],
                BOOT_METADATA_STORE_RECORD_LENGTH))
        {
            store_snapshot.last_result =
                BOOT_METADATA_STORE_RESULT_IO_ERROR;
            return false;
        }

        const BootMetadataRecordState record_state =
            BootMetadataStore_DecodeRecord(
                scan_records[index],
                &scan_metadata[index],
                &scan_generation[index]
            );
        switch (record_state)
        {
            case BOOT_METADATA_RECORD_VALID:
                scan_valid[index] = true;
                BootMetadataStore_Increment(
                    &store_snapshot.valid_records
                );
                break;

            case BOOT_METADATA_RECORD_EMPTY:
                BootMetadataStore_Increment(
                    &store_snapshot.empty_records
                );
                break;

            case BOOT_METADATA_RECORD_UNCOMMITTED:
                BootMetadataStore_Increment(
                    &store_snapshot.uncommitted_records
                );
                nonempty_invalid_records++;
                break;

            case BOOT_METADATA_RECORD_FORMAT_ERROR:
                BootMetadataStore_Increment(
                    &store_snapshot.format_failures
                );
                nonempty_invalid_records++;
                break;

            case BOOT_METADATA_RECORD_SEMANTIC_ERROR:
                BootMetadataStore_Increment(
                    &store_snapshot.semantic_failures
                );
                nonempty_invalid_records++;
                break;

            case BOOT_METADATA_RECORD_CRC_ERROR:
            default:
                BootMetadataStore_Increment(
                    &store_snapshot.crc_failures
                );
                nonempty_invalid_records++;
                break;
        }
    }

    if (store_snapshot.valid_records == 0U)
    {
        if (nonempty_invalid_records != 0U)
        {
            store_snapshot.last_result =
                BOOT_METADATA_STORE_RESULT_CORRUPT;
            return false;
        }
        store_snapshot.ready = true;
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_NOT_FOUND;
        return true;
    }

    uint8_t newest_index;
    if (!BootMetadataStore_ResolveNewest(&newest_index))
    {
        store_snapshot.generation_conflict = true;
        BootMetadataStore_Increment(&store_snapshot.conflicts);
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_CONFLICT;
        return false;
    }

    cached_metadata = scan_metadata[newest_index];
    store_snapshot.ready = true;
    store_snapshot.has_record = true;
    store_snapshot.recovered =
        (store_snapshot.valid_records > 1U) ||
        (nonempty_invalid_records != 0U);
    store_snapshot.active_record_index = newest_index;
    store_snapshot.active_generation = scan_generation[newest_index];
    store_snapshot.active_state = cached_metadata.state;
    store_snapshot.last_result = BOOT_METADATA_STORE_RESULT_READY;
    return true;
}

BootMetadataStoreResult BootMetadataStore_Load(
    BootMetadata *metadata,
    uint32_t *generation
)
{
    BootMetadataStore_Increment(&store_snapshot.load_attempts);

    if ((metadata == NULL) || (generation == NULL))
    {
        BootMetadataStore_Increment(
            &store_snapshot.invalid_argument_failures
        );
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_INVALID_ARGUMENT;
        return store_snapshot.last_result;
    }
    if (!store_snapshot.ready)
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_NOT_READY;
        return store_snapshot.last_result;
    }
    if (!store_snapshot.has_record)
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_NOT_FOUND;
        return store_snapshot.last_result;
    }

    *metadata = cached_metadata;
    *generation = store_snapshot.active_generation;
    BootMetadataStore_Increment(&store_snapshot.successful_loads);
    store_snapshot.last_result = BOOT_METADATA_STORE_RESULT_LOADED;
    return store_snapshot.last_result;
}

BootMetadataStoreResult BootMetadataStore_Store(
    const BootMetadata *metadata
)
{
    BootMetadataStore_Increment(&store_snapshot.store_attempts);

    if (metadata == NULL)
    {
        BootMetadataStore_Increment(
            &store_snapshot.invalid_argument_failures
        );
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_INVALID_ARGUMENT;
        return store_snapshot.last_result;
    }
    if (!store_snapshot.ready)
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_NOT_READY;
        return store_snapshot.last_result;
    }
    if (!BootPolicy_MetadataIsValid(metadata))
    {
        BootMetadataStore_Increment(
            &store_snapshot.invalid_argument_failures
        );
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_INVALID_METADATA;
        return store_snapshot.last_result;
    }
    if ((!store_snapshot.has_record &&
         (metadata->state != BOOT_METADATA_STATE_CONFIRMED)) ||
        (store_snapshot.has_record &&
         !BootPolicy_IsAllowedSuccessor(
             &cached_metadata,
             metadata)))
    {
        BootMetadataStore_Increment(
            &store_snapshot.invalid_argument_failures
        );
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_INVALID_METADATA;
        return store_snapshot.last_result;
    }

    const uint8_t target_index = store_snapshot.has_record ?
        (uint8_t)((store_snapshot.active_record_index + 1U) %
                  BOOT_METADATA_STORE_RECORD_COUNT) :
        0U;
    const uint32_t next_generation = store_snapshot.has_record ?
        store_snapshot.active_generation + 1U :
        1U;
    const uint16_t target_address =
        BootMetadataStore_RecordAddress(target_index);

    BootMetadataStore_EncodeRecord(
        metadata,
        next_generation,
        encoded_record
    );

    if (!BootMetadataStore_Write(
            (uint16_t)(target_address +
                       BOOT_METADATA_COMMIT_OFFSET),
            invalid_commit,
            sizeof(invalid_commit)) ||
        !BootMetadataStore_Write(
            target_address,
            encoded_record,
            BOOT_METADATA_RECORD_BODY_LENGTH))
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_IO_ERROR;
        return store_snapshot.last_result;
    }

    if (!BootMetadataStore_Read(
            target_address,
            verification_buffer,
            BOOT_METADATA_RECORD_BODY_LENGTH))
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_IO_ERROR;
        return store_snapshot.last_result;
    }
    if (memcmp(verification_buffer,
               encoded_record,
               BOOT_METADATA_RECORD_BODY_LENGTH) != 0)
    {
        BootMetadataStore_Increment(
            &store_snapshot.verification_failures
        );
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_VERIFICATION_FAILED;
        return store_snapshot.last_result;
    }

    if (!BootMetadataStore_Write(
            (uint16_t)(target_address +
                       BOOT_METADATA_COMMIT_OFFSET),
            boot_metadata_commit,
            sizeof(boot_metadata_commit)))
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_IO_ERROR;
        return store_snapshot.last_result;
    }

    uint8_t committed[sizeof(boot_metadata_commit)];
    if (!BootMetadataStore_Read(
            (uint16_t)(target_address +
                       BOOT_METADATA_COMMIT_OFFSET),
            committed,
            sizeof(committed)))
    {
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_IO_ERROR;
        return store_snapshot.last_result;
    }
    if (memcmp(committed,
               boot_metadata_commit,
               sizeof(committed)) != 0)
    {
        BootMetadataStore_Increment(
            &store_snapshot.verification_failures
        );
        store_snapshot.last_result =
            BOOT_METADATA_STORE_RESULT_VERIFICATION_FAILED;
        return store_snapshot.last_result;
    }

    cached_metadata = *metadata;
    store_snapshot.has_record = true;
    store_snapshot.active_record_index = target_index;
    store_snapshot.active_generation = next_generation;
    store_snapshot.active_state = metadata->state;
    BootMetadataStore_Increment(&store_snapshot.successful_stores);
    store_snapshot.last_result = BOOT_METADATA_STORE_RESULT_STORED;
    return store_snapshot.last_result;
}

bool BootMetadataStore_GetSnapshot(
    BootMetadataStoreSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = store_snapshot;
    return true;
}

const char *BootMetadataStore_ResultToString(
    BootMetadataStoreResult result
)
{
    switch (result)
    {
        case BOOT_METADATA_STORE_RESULT_READY:
            return "READY";
        case BOOT_METADATA_STORE_RESULT_NOT_FOUND:
            return "NOT_FOUND";
        case BOOT_METADATA_STORE_RESULT_LOADED:
            return "LOADED";
        case BOOT_METADATA_STORE_RESULT_STORED:
            return "STORED";
        case BOOT_METADATA_STORE_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";
        case BOOT_METADATA_STORE_RESULT_NOT_READY:
            return "NOT_READY";
        case BOOT_METADATA_STORE_RESULT_INVALID_METADATA:
            return "INVALID_METADATA";
        case BOOT_METADATA_STORE_RESULT_CORRUPT:
            return "CORRUPT";
        case BOOT_METADATA_STORE_RESULT_CONFLICT:
            return "CONFLICT";
        case BOOT_METADATA_STORE_RESULT_IO_ERROR:
            return "IO_ERROR";
        case BOOT_METADATA_STORE_RESULT_VERIFICATION_FAILED:
            return "VERIFICATION_FAILED";
        case BOOT_METADATA_STORE_RESULT_NONE:
        default:
            return "NONE";
    }
}
