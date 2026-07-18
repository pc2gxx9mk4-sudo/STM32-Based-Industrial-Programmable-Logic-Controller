/**
 * @file staged_image_storage.c
 * @brief Implements cooperative dual-slot external-NOR image staging.
 */

#include "staged_image_storage.h"

#include "nor_flash_device.h"

#include <limits.h>
#include <string.h>

#ifndef STAGED_IMAGE_STORAGE_COUNTER_MAX
#define STAGED_IMAGE_STORAGE_COUNTER_MAX UINT32_MAX
#endif

#define STAGED_IMAGE_MANIFEST_FORMAT_VERSION 1U
#define STAGED_IMAGE_METADATA_CRC_OFFSET 248U
#define STAGED_IMAGE_COMMIT_OFFSET 252U
#define STAGED_IMAGE_MANIFEST_BODY_LENGTH 252U
#define STAGED_IMAGE_SERIAL_HALF_RANGE 0x80000000UL
#define STAGED_IMAGE_CRC_INITIAL 0xFFFFFFFFUL

typedef enum
{
    STAGED_IMAGE_LOW_LEVEL_NONE = 0,
    STAGED_IMAGE_LOW_LEVEL_ERASE,
    STAGED_IMAGE_LOW_LEVEL_WRITE_DATA,
    STAGED_IMAGE_LOW_LEVEL_WRITE_MANIFEST_BODY,
    STAGED_IMAGE_LOW_LEVEL_WRITE_COMMIT
} StagedImageLowLevelAction;

static const uint8_t manifest_magic[4] =
{
    'S', 'I', 'M', '1'
};

static const uint8_t commit_marker[4] =
{
    'C', 'M', 'I', 'T'
};

static StagedImageStorageSnapshot storage_snapshot;
static StagedImageSlotInfo slot_info[STAGED_IMAGE_SLOT_COUNT];
static StagedImageManifest active_manifest;
static uint32_t active_generation;
static uint32_t crc_accumulator;
static uint8_t pending_data[NOR_FLASH_DEVICE_PAGE_SIZE];
static uint16_t pending_data_length;
static uint32_t pending_data_address;
static uint8_t manifest_buffer[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
static StagedImageLowLevelAction low_level_action;

_Static_assert(
    STAGED_IMAGE_SLOT_COUNT == 2U,
    "Generation recovery requires exactly two staging slots"
);

_Static_assert(
    STAGED_IMAGE_SLOT_SIZE_BYTES * STAGED_IMAGE_SLOT_COUNT ==
        0x00100000UL,
    "Staging slots must remain inside the first NOR mebibyte"
);

_Static_assert(
    STAGED_IMAGE_MANIFEST_SIZE_BYTES ==
        NOR_FLASH_DEVICE_PAGE_SIZE,
    "Manifest record must occupy exactly one NOR page"
);

_Static_assert(
    STAGED_IMAGE_DATA_OFFSET_BYTES ==
        NOR_FLASH_DEVICE_SECTOR_SIZE,
    "Each slot must reserve one complete manifest sector"
);

static void StagedImageStorage_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)STAGED_IMAGE_STORAGE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void StagedImageStorage_Add(
    uint32_t *counter,
    size_t value
)
{
    if (counter == NULL)
    {
        return;
    }

    const uint32_t maximum =
        (uint32_t)STAGED_IMAGE_STORAGE_COUNTER_MAX;

    if (*counter >= maximum)
    {
        return;
    }

    if ((value > (size_t)maximum) ||
        ((uint32_t)value > (maximum - *counter)))
    {
        *counter = maximum;
        return;
    }

    *counter += (uint32_t)value;
}

static uint32_t StagedImageStorage_GetSlotBase(
    StagedImageSlot slot
)
{
    return (uint32_t)slot * STAGED_IMAGE_SLOT_SIZE_BYTES;
}

static uint32_t StagedImageStorage_GetImageBase(
    StagedImageSlot slot
)
{
    return StagedImageStorage_GetSlotBase(slot) +
           STAGED_IMAGE_DATA_OFFSET_BYTES;
}

static uint16_t StagedImageStorage_ReadU16(
    const uint8_t *data
)
{
    return (uint16_t)data[0] |
           ((uint16_t)data[1] << 8U);
}

static uint32_t StagedImageStorage_ReadU32(
    const uint8_t *data
)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8U) |
           ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static void StagedImageStorage_WriteU16(
    uint8_t *data,
    uint16_t value
)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
}

static void StagedImageStorage_WriteU32(
    uint8_t *data,
    uint32_t value
)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U);
    data[3] = (uint8_t)(value >> 24U);
}

static uint32_t StagedImageStorage_UpdateCrc32(
    uint32_t crc,
    const uint8_t *data,
    size_t length
)
{
    for (size_t index = 0U; index < length; index++)
    {
        crc ^= data[index];

        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            const uint32_t mask =
                (uint32_t)(0U - (crc & 1U));
            crc = (crc >> 1U) ^
                  (0xEDB88320UL & mask);
        }
    }

    return crc;
}

static uint32_t StagedImageStorage_CalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    return StagedImageStorage_UpdateCrc32(
               STAGED_IMAGE_CRC_INITIAL,
               data,
               length) ^
           STAGED_IMAGE_CRC_INITIAL;
}

static bool StagedImageStorage_IsErased(
    const uint8_t *data,
    size_t length
)
{
    for (size_t index = 0U; index < length; index++)
    {
        if (data[index] != 0xFFU)
        {
            return false;
        }
    }

    return true;
}

static bool StagedImageStorage_ReservedBytesAreErased(
    const uint8_t *record
)
{
    if (record[11] != 0xFFU)
    {
        return false;
    }

    return StagedImageStorage_IsErased(
        &record[128],
        STAGED_IMAGE_METADATA_CRC_OFFSET - 128U
    );
}

static bool StagedImageStorage_ParseManifest(
    StagedImageSlot expected_slot,
    const uint8_t *record,
    StagedImageSlotInfo *info
)
{
    if (StagedImageStorage_IsErased(
            record,
            STAGED_IMAGE_MANIFEST_SIZE_BYTES))
    {
        StagedImageStorage_Increment(
            &storage_snapshot.empty_manifest_count
        );
        return false;
    }

    if (memcmp(
            &record[STAGED_IMAGE_COMMIT_OFFSET],
            commit_marker,
            sizeof(commit_marker)) != 0)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.uncommitted_manifest_count
        );
        return false;
    }

    if ((memcmp(record, manifest_magic, sizeof(manifest_magic)) != 0) ||
        (StagedImageStorage_ReadU16(&record[4]) !=
         STAGED_IMAGE_MANIFEST_FORMAT_VERSION) ||
        (StagedImageStorage_ReadU16(&record[6]) !=
         STAGED_IMAGE_MANIFEST_SIZE_BYTES) ||
        (record[8] != (uint8_t)expected_slot) ||
        !StagedImageStorage_ReservedBytesAreErased(record))
    {
        StagedImageStorage_Increment(
            &storage_snapshot.format_failures
        );
        return false;
    }

    const uint32_t stored_metadata_crc =
        StagedImageStorage_ReadU32(
            &record[STAGED_IMAGE_METADATA_CRC_OFFSET]
        );
    const uint32_t calculated_metadata_crc =
        StagedImageStorage_CalculateCrc32(
            record,
            STAGED_IMAGE_METADATA_CRC_OFFSET
        );

    if (stored_metadata_crc != calculated_metadata_crc)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.metadata_crc_failures
        );
        return false;
    }

    const uint32_t firmware_version =
        StagedImageStorage_ReadU32(&record[16]);
    const uint32_t target_id =
        StagedImageStorage_ReadU32(&record[20]);
    const uint32_t image_length =
        StagedImageStorage_ReadU32(&record[24]);

    if ((record[9] == 0U) ||
        (firmware_version == 0U) ||
        (target_id == 0U) ||
        (image_length == 0U) ||
        (image_length > STAGED_IMAGE_MAX_LENGTH_BYTES))
    {
        StagedImageStorage_Increment(
            &storage_snapshot.semantic_failures
        );
        return false;
    }

    memset(info, 0, sizeof(*info));
    info->manifest_valid = true;
    info->generation = StagedImageStorage_ReadU32(&record[12]);
    info->manifest.signature_algorithm = record[9];
    info->manifest.signing_key_id = record[10];
    info->manifest.firmware_version = firmware_version;
    info->manifest.target_id = target_id;
    info->manifest.image_length = image_length;
    info->manifest.image_crc32 =
        StagedImageStorage_ReadU32(&record[28]);
    memcpy(
        info->manifest.image_sha256,
        &record[32],
        STAGED_IMAGE_SHA256_LENGTH
    );
    memcpy(
        info->manifest.signature,
        &record[64],
        STAGED_IMAGE_SIGNATURE_LENGTH
    );
    StagedImageStorage_Increment(
        &storage_snapshot.valid_manifest_count
    );
    return true;
}

static bool StagedImageStorage_RecoverGeneration(void)
{
    const bool slot_a_valid =
        slot_info[STAGED_IMAGE_SLOT_A].manifest_valid;
    const bool slot_b_valid =
        slot_info[STAGED_IMAGE_SLOT_B].manifest_valid;

    storage_snapshot.newest_slot = STAGED_IMAGE_SLOT_NONE;
    storage_snapshot.newest_generation = 0U;
    storage_snapshot.next_generation = 1U;

    if (!slot_a_valid && !slot_b_valid)
    {
        return true;
    }

    if (slot_a_valid && !slot_b_valid)
    {
        storage_snapshot.newest_slot = STAGED_IMAGE_SLOT_A;
    }
    else if (!slot_a_valid && slot_b_valid)
    {
        storage_snapshot.newest_slot = STAGED_IMAGE_SLOT_B;
    }
    else
    {
        const uint32_t generation_a =
            slot_info[STAGED_IMAGE_SLOT_A].generation;
        const uint32_t generation_b =
            slot_info[STAGED_IMAGE_SLOT_B].generation;
        const uint32_t difference = generation_a - generation_b;

        if ((difference == 0U) ||
            (difference == STAGED_IMAGE_SERIAL_HALF_RANGE))
        {
            storage_snapshot.recovery_conflict = true;
            storage_snapshot.last_result =
                STAGED_IMAGE_RESULT_RECOVERY_CONFLICT;
            return false;
        }

        storage_snapshot.newest_slot =
            (difference < STAGED_IMAGE_SERIAL_HALF_RANGE) ?
                STAGED_IMAGE_SLOT_A :
                STAGED_IMAGE_SLOT_B;
    }

    storage_snapshot.newest_generation =
        slot_info[storage_snapshot.newest_slot].generation;
    storage_snapshot.next_generation =
        storage_snapshot.newest_generation + 1U;
    return true;
}

static bool StagedImageStorage_ManifestIsValid(
    const StagedImageManifest *manifest
)
{
    return (manifest != NULL) &&
           (manifest->signature_algorithm != 0U) &&
           (manifest->firmware_version != 0U) &&
           (manifest->target_id != 0U) &&
           (manifest->image_length != 0U) &&
           (manifest->image_length <=
            STAGED_IMAGE_MAX_LENGTH_BYTES);
}

static void StagedImageStorage_BuildManifestRecord(void)
{
    memset(manifest_buffer, 0xFF, sizeof(manifest_buffer));
    memcpy(manifest_buffer, manifest_magic, sizeof(manifest_magic));
    StagedImageStorage_WriteU16(
        &manifest_buffer[4],
        STAGED_IMAGE_MANIFEST_FORMAT_VERSION
    );
    StagedImageStorage_WriteU16(
        &manifest_buffer[6],
        STAGED_IMAGE_MANIFEST_SIZE_BYTES
    );
    manifest_buffer[8] = (uint8_t)storage_snapshot.target_slot;
    manifest_buffer[9] = active_manifest.signature_algorithm;
    manifest_buffer[10] = active_manifest.signing_key_id;
    StagedImageStorage_WriteU32(
        &manifest_buffer[12],
        active_generation
    );
    StagedImageStorage_WriteU32(
        &manifest_buffer[16],
        active_manifest.firmware_version
    );
    StagedImageStorage_WriteU32(
        &manifest_buffer[20],
        active_manifest.target_id
    );
    StagedImageStorage_WriteU32(
        &manifest_buffer[24],
        active_manifest.image_length
    );
    StagedImageStorage_WriteU32(
        &manifest_buffer[28],
        active_manifest.image_crc32
    );
    memcpy(
        &manifest_buffer[32],
        active_manifest.image_sha256,
        STAGED_IMAGE_SHA256_LENGTH
    );
    memcpy(
        &manifest_buffer[64],
        active_manifest.signature,
        STAGED_IMAGE_SIGNATURE_LENGTH
    );

    const uint32_t metadata_crc =
        StagedImageStorage_CalculateCrc32(
            manifest_buffer,
            STAGED_IMAGE_METADATA_CRC_OFFSET
        );
    StagedImageStorage_WriteU32(
        &manifest_buffer[STAGED_IMAGE_METADATA_CRC_OFFSET],
        metadata_crc
    );
}

static void StagedImageStorage_FailMedia(void)
{
    NorFlashDeviceSnapshot nor_snapshot;

    storage_snapshot.phase = STAGED_IMAGE_PHASE_FAILED;
    storage_snapshot.last_result =
        STAGED_IMAGE_RESULT_MEDIA_FAILURE;
    storage_snapshot.low_level_operation_pending = false;
    low_level_action = STAGED_IMAGE_LOW_LEVEL_NONE;
    StagedImageStorage_Increment(
        &storage_snapshot.media_failures
    );

    if (NorFlashDevice_GetSnapshot(&nor_snapshot))
    {
        storage_snapshot.ready = nor_snapshot.ready;
    }
    else
    {
        storage_snapshot.ready = false;
    }
}

static void StagedImageStorage_CompleteAbort(void)
{
    storage_snapshot.abort_requested = false;
    storage_snapshot.low_level_operation_pending = false;
    storage_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
    storage_snapshot.last_result = STAGED_IMAGE_RESULT_ABORTED;
    low_level_action = STAGED_IMAGE_LOW_LEVEL_NONE;
    StagedImageStorage_Increment(
        &storage_snapshot.successful_aborts
    );
}

static void StagedImageStorage_CompleteLowLevelOperation(void)
{
    NorFlashDeviceSnapshot nor_snapshot;

    if (!NorFlashDevice_GetSnapshot(&nor_snapshot) ||
        (nor_snapshot.last_result != NOR_FLASH_RESULT_SUCCESS))
    {
        StagedImageStorage_FailMedia();
        return;
    }

    storage_snapshot.low_level_operation_pending = false;

    if (storage_snapshot.abort_requested)
    {
        if (low_level_action == STAGED_IMAGE_LOW_LEVEL_ERASE)
        {
            StagedImageStorage_Increment(
                &storage_snapshot.sectors_erased
            );
        }
        else if (low_level_action ==
                 STAGED_IMAGE_LOW_LEVEL_WRITE_DATA)
        {
            StagedImageStorage_Increment(
                &storage_snapshot.successful_writes
            );
            StagedImageStorage_Add(
                &storage_snapshot.bytes_written,
                pending_data_length
            );
        }

        StagedImageStorage_CompleteAbort();
        return;
    }

    switch (low_level_action)
    {
        case STAGED_IMAGE_LOW_LEVEL_ERASE:
            storage_snapshot.next_erase_address +=
                NOR_FLASH_DEVICE_SECTOR_SIZE;
            StagedImageStorage_Increment(
                &storage_snapshot.sectors_erased
            );
            break;

        case STAGED_IMAGE_LOW_LEVEL_WRITE_DATA:
            crc_accumulator =
                StagedImageStorage_UpdateCrc32(
                    crc_accumulator,
                    pending_data,
                    pending_data_length
                );
            storage_snapshot.received_length +=
                pending_data_length;
            storage_snapshot.running_crc32 =
                crc_accumulator ^ STAGED_IMAGE_CRC_INITIAL;
            storage_snapshot.phase =
                STAGED_IMAGE_PHASE_READY_FOR_DATA;
            storage_snapshot.last_result =
                STAGED_IMAGE_RESULT_SUCCESS;
            StagedImageStorage_Increment(
                &storage_snapshot.successful_writes
            );
            StagedImageStorage_Add(
                &storage_snapshot.bytes_written,
                pending_data_length
            );
            break;

        case STAGED_IMAGE_LOW_LEVEL_WRITE_MANIFEST_BODY:
            storage_snapshot.phase =
                STAGED_IMAGE_PHASE_FINALIZE_COMMIT;
            break;

        case STAGED_IMAGE_LOW_LEVEL_WRITE_COMMIT:
            slot_info[storage_snapshot.target_slot].manifest_valid =
                true;
            slot_info[storage_snapshot.target_slot].generation =
                active_generation;
            slot_info[storage_snapshot.target_slot].manifest =
                active_manifest;
            storage_snapshot.newest_slot =
                storage_snapshot.target_slot;
            storage_snapshot.newest_generation =
                active_generation;
            storage_snapshot.next_generation =
                active_generation + 1U;
            storage_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
            storage_snapshot.last_result =
                STAGED_IMAGE_RESULT_SUCCESS;
            StagedImageStorage_Increment(
                &storage_snapshot.successful_finalizations
            );
            break;

        case STAGED_IMAGE_LOW_LEVEL_NONE:
        default:
            StagedImageStorage_FailMedia();
            return;
    }

    low_level_action = STAGED_IMAGE_LOW_LEVEL_NONE;
}

bool StagedImageStorage_Init(void)
{
    NorFlashDeviceSnapshot nor_snapshot;

    memset(&storage_snapshot, 0, sizeof(storage_snapshot));
    memset(slot_info, 0, sizeof(slot_info));
    memset(&active_manifest, 0, sizeof(active_manifest));
    memset(pending_data, 0, sizeof(pending_data));
    memset(manifest_buffer, 0xFF, sizeof(manifest_buffer));
    active_generation = 0U;
    crc_accumulator = STAGED_IMAGE_CRC_INITIAL;
    pending_data_length = 0U;
    pending_data_address = 0U;
    low_level_action = STAGED_IMAGE_LOW_LEVEL_NONE;
    storage_snapshot.initialized = true;
    storage_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
    storage_snapshot.target_slot = STAGED_IMAGE_SLOT_NONE;
    storage_snapshot.newest_slot = STAGED_IMAGE_SLOT_NONE;
    storage_snapshot.read_lease_slot = STAGED_IMAGE_SLOT_NONE;
    storage_snapshot.next_generation = 1U;
    StagedImageStorage_Increment(
        &storage_snapshot.initialization_attempts
    );

    if (!NorFlashDevice_GetSnapshot(&nor_snapshot) ||
        !nor_snapshot.ready)
    {
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_NOT_READY;
        return false;
    }

    uint8_t record[STAGED_IMAGE_MANIFEST_SIZE_BYTES];

    for (uint8_t slot = 0U;
         slot < STAGED_IMAGE_SLOT_COUNT;
         slot++)
    {
        if (!NorFlashDevice_Read(
                StagedImageStorage_GetSlotBase(
                    (StagedImageSlot)slot),
                record,
                sizeof(record)))
        {
            StagedImageStorage_Increment(
                &storage_snapshot.recovery_io_failures
            );
            storage_snapshot.last_result =
                STAGED_IMAGE_RESULT_MEDIA_FAILURE;
            return false;
        }

        (void)StagedImageStorage_ParseManifest(
            (StagedImageSlot)slot,
            record,
            &slot_info[slot]
        );
    }

    if (!StagedImageStorage_RecoverGeneration())
    {
        return false;
    }

    storage_snapshot.ready = true;
    storage_snapshot.last_result = STAGED_IMAGE_RESULT_SUCCESS;
    return true;
}

bool StagedImageStorage_StartPrepare(
    StagedImageSlot slot,
    const StagedImageManifest *manifest,
    uint32_t now_ms
)
{
    (void)now_ms;

    if (!storage_snapshot.ready)
    {
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_NOT_READY;
        return false;
    }

    if (StagedImageStorage_HasPendingWork() ||
        (storage_snapshot.phase ==
         STAGED_IMAGE_PHASE_READY_FOR_DATA) ||
        storage_snapshot.read_lease_active)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.busy_rejections
        );
        storage_snapshot.last_result = STAGED_IMAGE_RESULT_BUSY;
        return false;
    }

    if (((slot != STAGED_IMAGE_SLOT_A) &&
         (slot != STAGED_IMAGE_SLOT_B)) ||
        !StagedImageStorage_ManifestIsValid(manifest))
    {
        StagedImageStorage_Increment(
            &storage_snapshot.invalid_request_count
        );
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_INVALID_ARGUMENT;
        return false;
    }

    if (slot == storage_snapshot.newest_slot)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.preserve_newest_rejections
        );
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_PRESERVE_NEWEST;
        return false;
    }

    active_manifest = *manifest;
    active_generation = storage_snapshot.next_generation;
    slot_info[slot].manifest_valid = false;
    storage_snapshot.target_slot = slot;
    storage_snapshot.expected_length = manifest->image_length;
    storage_snapshot.received_length = 0U;
    storage_snapshot.running_crc32 = 0U;
    storage_snapshot.next_erase_address =
        StagedImageStorage_GetSlotBase(slot);

    const uint32_t rounded_image_length =
        (manifest->image_length +
         (NOR_FLASH_DEVICE_SECTOR_SIZE - 1U)) &
        ~(NOR_FLASH_DEVICE_SECTOR_SIZE - 1U);
    storage_snapshot.erase_end_address =
        StagedImageStorage_GetImageBase(slot) +
        rounded_image_length;
    storage_snapshot.phase =
        STAGED_IMAGE_PHASE_PREPARE_ERASE;
    storage_snapshot.last_result =
        STAGED_IMAGE_RESULT_IN_PROGRESS;
    storage_snapshot.low_level_operation_pending = false;
    crc_accumulator = STAGED_IMAGE_CRC_INITIAL;
    pending_data_length = 0U;
    low_level_action = STAGED_IMAGE_LOW_LEVEL_NONE;
    StagedImageStorage_Increment(
        &storage_snapshot.prepare_requests
    );
    return true;
}

bool StagedImageStorage_StartWrite(
    uint32_t offset,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    (void)now_ms;

    if (!storage_snapshot.ready)
    {
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_NOT_READY;
        return false;
    }

    if (storage_snapshot.phase !=
        STAGED_IMAGE_PHASE_READY_FOR_DATA)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.busy_rejections
        );
        return false;
    }

    if (offset != storage_snapshot.received_length)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.out_of_order_rejections
        );
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_OUT_OF_ORDER;
        return false;
    }

    const uint32_t image_address =
        StagedImageStorage_GetImageBase(
            storage_snapshot.target_slot) +
        offset;

    if ((data == NULL) ||
        (length == 0U) ||
        (length > NOR_FLASH_DEVICE_PAGE_SIZE) ||
        (length > (storage_snapshot.expected_length - offset)) ||
        (((image_address &
           (NOR_FLASH_DEVICE_PAGE_SIZE - 1U)) +
          length) > NOR_FLASH_DEVICE_PAGE_SIZE))
    {
        StagedImageStorage_Increment(
            &storage_snapshot.invalid_request_count
        );
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_INVALID_ARGUMENT;
        return false;
    }

    memcpy(pending_data, data, length);
    pending_data_length = (uint16_t)length;
    pending_data_address = image_address;
    storage_snapshot.phase = STAGED_IMAGE_PHASE_WRITE_DATA;
    storage_snapshot.last_result =
        STAGED_IMAGE_RESULT_IN_PROGRESS;
    StagedImageStorage_Increment(
        &storage_snapshot.write_requests
    );
    return true;
}

bool StagedImageStorage_StartFinalize(uint32_t now_ms)
{
    (void)now_ms;

    if (!storage_snapshot.ready)
    {
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_NOT_READY;
        return false;
    }

    if (storage_snapshot.phase !=
        STAGED_IMAGE_PHASE_READY_FOR_DATA)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.busy_rejections
        );
        return false;
    }

    StagedImageStorage_Increment(
        &storage_snapshot.finalize_requests
    );

    if (storage_snapshot.received_length !=
        storage_snapshot.expected_length)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.out_of_order_rejections
        );
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_OUT_OF_ORDER;
        return false;
    }

    const uint32_t completed_crc =
        crc_accumulator ^ STAGED_IMAGE_CRC_INITIAL;

    if (completed_crc != active_manifest.image_crc32)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.image_crc_failures
        );
        storage_snapshot.phase = STAGED_IMAGE_PHASE_FAILED;
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_CRC_MISMATCH;
        return false;
    }

    StagedImageStorage_BuildManifestRecord();
    storage_snapshot.phase = STAGED_IMAGE_PHASE_FINALIZE_BODY;
    storage_snapshot.last_result =
        STAGED_IMAGE_RESULT_IN_PROGRESS;
    return true;
}

bool StagedImageStorage_RequestAbort(void)
{
    if (!storage_snapshot.ready)
    {
        storage_snapshot.last_result =
            STAGED_IMAGE_RESULT_NOT_READY;
        return false;
    }

    if ((storage_snapshot.phase == STAGED_IMAGE_PHASE_IDLE) ||
        (storage_snapshot.phase == STAGED_IMAGE_PHASE_FAILED) ||
        (storage_snapshot.phase ==
         STAGED_IMAGE_PHASE_FINALIZE_COMMIT) ||
        (low_level_action ==
         STAGED_IMAGE_LOW_LEVEL_WRITE_COMMIT))
    {
        StagedImageStorage_Increment(
            &storage_snapshot.invalid_request_count
        );
        return false;
    }

    StagedImageStorage_Increment(
        &storage_snapshot.abort_requests
    );

    if ((storage_snapshot.phase ==
         STAGED_IMAGE_PHASE_READY_FOR_DATA) ||
        !storage_snapshot.low_level_operation_pending)
    {
        StagedImageStorage_CompleteAbort();
        return true;
    }

    storage_snapshot.abort_requested = true;
    return true;
}

void StagedImageStorage_Process(uint32_t now_ms)
{
    if (!storage_snapshot.ready)
    {
        return;
    }

    if (NorFlashDevice_IsBusy())
    {
        NorFlashDevice_Process(now_ms);
        return;
    }

    if (storage_snapshot.low_level_operation_pending)
    {
        StagedImageStorage_CompleteLowLevelOperation();
        return;
    }

    if (storage_snapshot.abort_requested)
    {
        StagedImageStorage_CompleteAbort();
        return;
    }

    bool accepted = false;

    switch (storage_snapshot.phase)
    {
        case STAGED_IMAGE_PHASE_PREPARE_ERASE:
            if (storage_snapshot.next_erase_address >=
                storage_snapshot.erase_end_address)
            {
                storage_snapshot.phase =
                    STAGED_IMAGE_PHASE_READY_FOR_DATA;
                storage_snapshot.last_result =
                    STAGED_IMAGE_RESULT_SUCCESS;
                StagedImageStorage_Increment(
                    &storage_snapshot.successful_preparations
                );
                return;
            }

            accepted = NorFlashDevice_StartSectorErase(
                storage_snapshot.next_erase_address,
                now_ms
            );
            low_level_action = STAGED_IMAGE_LOW_LEVEL_ERASE;
            break;

        case STAGED_IMAGE_PHASE_WRITE_DATA:
            accepted = NorFlashDevice_StartPageProgram(
                pending_data_address,
                pending_data,
                pending_data_length,
                now_ms
            );
            low_level_action = STAGED_IMAGE_LOW_LEVEL_WRITE_DATA;
            break;

        case STAGED_IMAGE_PHASE_FINALIZE_BODY:
            accepted = NorFlashDevice_StartPageProgram(
                StagedImageStorage_GetSlotBase(
                    storage_snapshot.target_slot),
                manifest_buffer,
                STAGED_IMAGE_MANIFEST_BODY_LENGTH,
                now_ms
            );
            low_level_action =
                STAGED_IMAGE_LOW_LEVEL_WRITE_MANIFEST_BODY;
            break;

        case STAGED_IMAGE_PHASE_FINALIZE_COMMIT:
            accepted = NorFlashDevice_StartPageProgram(
                StagedImageStorage_GetSlotBase(
                    storage_snapshot.target_slot) +
                    STAGED_IMAGE_COMMIT_OFFSET,
                commit_marker,
                sizeof(commit_marker),
                now_ms
            );
            low_level_action =
                STAGED_IMAGE_LOW_LEVEL_WRITE_COMMIT;
            break;

        case STAGED_IMAGE_PHASE_IDLE:
        case STAGED_IMAGE_PHASE_READY_FOR_DATA:
        case STAGED_IMAGE_PHASE_FAILED:
        default:
            return;
    }

    if (!accepted)
    {
        StagedImageStorage_FailMedia();
        return;
    }

    storage_snapshot.low_level_operation_pending = true;
}

bool StagedImageStorage_HasPendingWork(void)
{
    return storage_snapshot.low_level_operation_pending ||
           (storage_snapshot.phase ==
            STAGED_IMAGE_PHASE_PREPARE_ERASE) ||
           (storage_snapshot.phase ==
            STAGED_IMAGE_PHASE_WRITE_DATA) ||
           (storage_snapshot.phase ==
            STAGED_IMAGE_PHASE_FINALIZE_BODY) ||
           (storage_snapshot.phase ==
            STAGED_IMAGE_PHASE_FINALIZE_COMMIT);
}

bool StagedImageStorage_AcquireReadLease(StagedImageSlot slot)
{
    StagedImageStorage_Increment(
        &storage_snapshot.read_lease_requests
    );

    if (!storage_snapshot.ready ||
        storage_snapshot.read_lease_active ||
        StagedImageStorage_HasPendingWork() ||
        (storage_snapshot.phase != STAGED_IMAGE_PHASE_IDLE) ||
        ((slot != STAGED_IMAGE_SLOT_A) &&
         (slot != STAGED_IMAGE_SLOT_B)) ||
        !slot_info[slot].manifest_valid)
    {
        StagedImageStorage_Increment(
            &storage_snapshot.read_lease_rejections
        );
        return false;
    }

    storage_snapshot.read_lease_active = true;
    storage_snapshot.read_lease_slot = slot;
    StagedImageStorage_Increment(
        &storage_snapshot.successful_read_leases
    );
    return true;
}

bool StagedImageStorage_ReleaseReadLease(StagedImageSlot slot)
{
    if (!storage_snapshot.read_lease_active ||
        (storage_snapshot.read_lease_slot != slot))
    {
        StagedImageStorage_Increment(
            &storage_snapshot.read_lease_rejections
        );
        return false;
    }

    storage_snapshot.read_lease_active = false;
    storage_snapshot.read_lease_slot = STAGED_IMAGE_SLOT_NONE;
    StagedImageStorage_Increment(
        &storage_snapshot.read_lease_releases
    );
    return true;
}

bool StagedImageStorage_IsReadLeaseHeld(StagedImageSlot slot)
{
    return storage_snapshot.read_lease_active &&
           (storage_snapshot.read_lease_slot == slot) &&
           ((slot == STAGED_IMAGE_SLOT_A) ||
            (slot == STAGED_IMAGE_SLOT_B));
}

bool StagedImageStorage_GetLeasedImageRange(
    StagedImageSlot slot,
    uint32_t *address,
    uint32_t *length
)
{
    if ((address == NULL) || (length == NULL) ||
        !StagedImageStorage_IsReadLeaseHeld(slot) ||
        !slot_info[slot].manifest_valid)
    {
        return false;
    }

    *address = StagedImageStorage_GetImageBase(slot);
    *length = slot_info[slot].manifest.image_length;
    return true;
}

bool StagedImageStorage_GetSlot(
    StagedImageSlot slot,
    StagedImageSlotInfo *info
)
{
    if (((slot != STAGED_IMAGE_SLOT_A) &&
         (slot != STAGED_IMAGE_SLOT_B)) ||
        (info == NULL))
    {
        return false;
    }

    *info = slot_info[slot];
    return true;
}

bool StagedImageStorage_GetSnapshot(
    StagedImageStorageSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = storage_snapshot;
    return true;
}

const char *StagedImageStorage_SlotToString(StagedImageSlot slot)
{
    switch (slot)
    {
        case STAGED_IMAGE_SLOT_A:
            return "A";

        case STAGED_IMAGE_SLOT_B:
            return "B";

        case STAGED_IMAGE_SLOT_NONE:
        default:
            return "NONE";
    }
}

const char *StagedImageStorage_PhaseToString(StagedImagePhase phase)
{
    switch (phase)
    {
        case STAGED_IMAGE_PHASE_PREPARE_ERASE:
            return "PREPARE_ERASE";

        case STAGED_IMAGE_PHASE_READY_FOR_DATA:
            return "READY_FOR_DATA";

        case STAGED_IMAGE_PHASE_WRITE_DATA:
            return "WRITE_DATA";

        case STAGED_IMAGE_PHASE_FINALIZE_BODY:
            return "FINALIZE_BODY";

        case STAGED_IMAGE_PHASE_FINALIZE_COMMIT:
            return "FINALIZE_COMMIT";

        case STAGED_IMAGE_PHASE_FAILED:
            return "FAILED";

        case STAGED_IMAGE_PHASE_IDLE:
        default:
            return "IDLE";
    }
}

const char *StagedImageStorage_ResultToString(StagedImageResult result)
{
    switch (result)
    {
        case STAGED_IMAGE_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";

        case STAGED_IMAGE_RESULT_SUCCESS:
            return "SUCCESS";

        case STAGED_IMAGE_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";

        case STAGED_IMAGE_RESULT_NOT_READY:
            return "NOT_READY";

        case STAGED_IMAGE_RESULT_BUSY:
            return "BUSY";

        case STAGED_IMAGE_RESULT_PRESERVE_NEWEST:
            return "PRESERVE_NEWEST";

        case STAGED_IMAGE_RESULT_OUT_OF_ORDER:
            return "OUT_OF_ORDER";

        case STAGED_IMAGE_RESULT_CRC_MISMATCH:
            return "CRC_MISMATCH";

        case STAGED_IMAGE_RESULT_ABORTED:
            return "ABORTED";

        case STAGED_IMAGE_RESULT_MEDIA_FAILURE:
            return "MEDIA_FAILURE";

        case STAGED_IMAGE_RESULT_RECOVERY_CONFLICT:
            return "RECOVERY_CONFLICT";

        case STAGED_IMAGE_RESULT_NONE:
        default:
            return "NONE";
    }
}
