/**
 * @file staged_image_storage_host_test.c
 * @brief Host recovery and fault-injection tests for staged image storage.
 */

#include "staged_image_storage.h"

#include "nor_flash_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_MEDIA_SIZE 0x00100000UL
#define HOST_OPERATION_LOG_CAPACITY 256U

typedef enum
{
    HOST_NOR_OPERATION_NONE = 0,
    HOST_NOR_OPERATION_ERASE,
    HOST_NOR_OPERATION_PROGRAM
} HostNorOperation;

typedef struct
{
    HostNorOperation operation;
    uint32_t address;
    uint16_t length;
} HostOperationLog;

static uint8_t host_media[HOST_MEDIA_SIZE];
static NorFlashDeviceSnapshot host_nor_snapshot;
static HostNorOperation host_pending_operation;
static uint32_t host_pending_address;
static uint16_t host_pending_length;
static uint8_t host_pending_data[NOR_FLASH_DEVICE_PAGE_SIZE];
static HostOperationLog host_operation_log[HOST_OPERATION_LOG_CAPACITY];
static size_t host_operation_log_count;
static uint32_t host_read_count;
static uint32_t host_process_count;
static uint32_t host_fail_read_number;
static bool host_fail_next_operation;
static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

static uint32_t HostUpdateCrc32(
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

static uint32_t HostCalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    return HostUpdateCrc32(0xFFFFFFFFUL, data, length) ^
           0xFFFFFFFFUL;
}

static void HostWriteU16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
}

static void HostWriteU32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U);
    data[3] = (uint8_t)(value >> 24U);
}

static uint32_t HostReadU32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8U) |
           ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static StagedImageManifest HostMakeManifest(
    uint32_t image_length,
    uint32_t image_crc32
)
{
    StagedImageManifest manifest;

    memset(&manifest, 0, sizeof(manifest));
    manifest.signature_algorithm = 1U;
    manifest.signing_key_id = 2U;
    manifest.firmware_version = 0x00010002UL;
    manifest.target_id = 0xF4460001UL;
    manifest.image_length = image_length;
    manifest.image_crc32 = image_crc32;

    for (uint8_t index = 0U;
         index < STAGED_IMAGE_SHA256_LENGTH;
         index++)
    {
        manifest.image_sha256[index] = (uint8_t)(0x20U + index);
    }

    for (uint8_t index = 0U;
         index < STAGED_IMAGE_SIGNATURE_LENGTH;
         index++)
    {
        manifest.signature[index] = (uint8_t)(0x80U + index);
    }

    return manifest;
}

static void HostBuildRecord(
    StagedImageSlot slot,
    uint32_t generation,
    const StagedImageManifest *manifest,
    uint8_t *record
)
{
    memset(record, 0xFF, STAGED_IMAGE_MANIFEST_SIZE_BYTES);
    record[0] = 'S';
    record[1] = 'I';
    record[2] = 'M';
    record[3] = '1';
    HostWriteU16(&record[4], 1U);
    HostWriteU16(
        &record[6],
        STAGED_IMAGE_MANIFEST_SIZE_BYTES
    );
    record[8] = (uint8_t)slot;
    record[9] = manifest->signature_algorithm;
    record[10] = manifest->signing_key_id;
    HostWriteU32(&record[12], generation);
    HostWriteU32(&record[16], manifest->firmware_version);
    HostWriteU32(&record[20], manifest->target_id);
    HostWriteU32(&record[24], manifest->image_length);
    HostWriteU32(&record[28], manifest->image_crc32);
    memcpy(
        &record[32],
        manifest->image_sha256,
        STAGED_IMAGE_SHA256_LENGTH
    );
    memcpy(
        &record[64],
        manifest->signature,
        STAGED_IMAGE_SIGNATURE_LENGTH
    );
    HostWriteU32(
        &record[248],
        HostCalculateCrc32(record, 248U)
    );
    record[252] = 'C';
    record[253] = 'M';
    record[254] = 'I';
    record[255] = 'T';
}

static void HostResetNorState(void)
{
    memset(&host_nor_snapshot, 0, sizeof(host_nor_snapshot));
    host_nor_snapshot.initialized = true;
    host_nor_snapshot.ready = true;
    host_nor_snapshot.last_result = NOR_FLASH_RESULT_NONE;
    host_pending_operation = HOST_NOR_OPERATION_NONE;
    host_pending_address = 0U;
    host_pending_length = 0U;
    memset(host_pending_data, 0, sizeof(host_pending_data));
    memset(host_operation_log, 0, sizeof(host_operation_log));
    host_operation_log_count = 0U;
    host_read_count = 0U;
    host_process_count = 0U;
    host_fail_read_number = 0U;
    host_fail_next_operation = false;
}

static void HostReset(void)
{
    memset(host_media, 0xFF, sizeof(host_media));
    HostResetNorState();
}

bool NorFlashDevice_GetSnapshot(NorFlashDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = host_nor_snapshot;
    return true;
}

bool NorFlashDevice_Read(
    uint32_t address,
    uint8_t *data,
    size_t length
)
{
    host_read_count++;

    if (!host_nor_snapshot.ready ||
        host_nor_snapshot.operation != NOR_FLASH_OPERATION_NONE ||
        (data == NULL) ||
        (length == 0U) ||
        (address >= HOST_MEDIA_SIZE) ||
        (length > (HOST_MEDIA_SIZE - address)))
    {
        return false;
    }

    if (host_read_count == host_fail_read_number)
    {
        host_nor_snapshot.ready = false;
        host_nor_snapshot.last_result =
            NOR_FLASH_RESULT_TRANSPORT_ERROR;
        return false;
    }

    memcpy(data, &host_media[address], length);
    host_nor_snapshot.last_result = NOR_FLASH_RESULT_SUCCESS;
    return true;
}

static bool HostStartOperation(
    HostNorOperation operation,
    uint32_t address,
    const uint8_t *data,
    size_t length
)
{
    if (!host_nor_snapshot.ready ||
        (host_pending_operation != HOST_NOR_OPERATION_NONE) ||
        (host_operation_log_count >= HOST_OPERATION_LOG_CAPACITY))
    {
        return false;
    }

    host_pending_operation = operation;
    host_pending_address = address;
    host_pending_length = (uint16_t)length;

    if (data != NULL)
    {
        memcpy(host_pending_data, data, length);
    }

    host_operation_log[host_operation_log_count].operation = operation;
    host_operation_log[host_operation_log_count].address = address;
    host_operation_log[host_operation_log_count].length =
        (uint16_t)length;
    host_operation_log_count++;
    host_nor_snapshot.operation =
        (operation == HOST_NOR_OPERATION_ERASE) ?
            NOR_FLASH_OPERATION_SECTOR_ERASE :
            NOR_FLASH_OPERATION_PAGE_PROGRAM;
    host_nor_snapshot.last_result = NOR_FLASH_RESULT_IN_PROGRESS;
    return true;
}

bool NorFlashDevice_StartSectorErase(
    uint32_t address,
    uint32_t now_ms
)
{
    (void)now_ms;

    if ((address & (NOR_FLASH_DEVICE_SECTOR_SIZE - 1U)) != 0U ||
        address >= HOST_MEDIA_SIZE ||
        (NOR_FLASH_DEVICE_SECTOR_SIZE >
         (HOST_MEDIA_SIZE - address)))
    {
        return false;
    }

    return HostStartOperation(
        HOST_NOR_OPERATION_ERASE,
        address,
        NULL,
        NOR_FLASH_DEVICE_SECTOR_SIZE
    );
}

bool NorFlashDevice_StartPageProgram(
    uint32_t address,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    (void)now_ms;

    if ((data == NULL) ||
        (length == 0U) ||
        (length > NOR_FLASH_DEVICE_PAGE_SIZE) ||
        (address >= HOST_MEDIA_SIZE) ||
        (length > (HOST_MEDIA_SIZE - address)) ||
        (((address & (NOR_FLASH_DEVICE_PAGE_SIZE - 1U)) +
          length) > NOR_FLASH_DEVICE_PAGE_SIZE))
    {
        return false;
    }

    return HostStartOperation(
        HOST_NOR_OPERATION_PROGRAM,
        address,
        data,
        length
    );
}

bool NorFlashDevice_IsBusy(void)
{
    return host_pending_operation != HOST_NOR_OPERATION_NONE;
}

void NorFlashDevice_Process(uint32_t now_ms)
{
    (void)now_ms;

    if (host_pending_operation == HOST_NOR_OPERATION_NONE)
    {
        return;
    }

    host_process_count++;

    if (host_fail_next_operation)
    {
        host_fail_next_operation = false;
        host_nor_snapshot.ready = false;
        host_nor_snapshot.last_result =
            NOR_FLASH_RESULT_TRANSPORT_ERROR;
    }
    else if (host_pending_operation == HOST_NOR_OPERATION_ERASE)
    {
        memset(
            &host_media[host_pending_address],
            0xFF,
            NOR_FLASH_DEVICE_SECTOR_SIZE
        );
        host_nor_snapshot.last_result = NOR_FLASH_RESULT_SUCCESS;
    }
    else
    {
        for (size_t index = 0U;
             index < host_pending_length;
             index++)
        {
            host_media[host_pending_address + index] &=
                host_pending_data[index];
        }

        host_nor_snapshot.last_result = NOR_FLASH_RESULT_SUCCESS;
    }

    host_pending_operation = HOST_NOR_OPERATION_NONE;
    host_nor_snapshot.operation = NOR_FLASH_OPERATION_NONE;
}

static void HostProcessOnce(uint32_t tick)
{
    const uint32_t process_before = host_process_count;
    StagedImageStorage_Process(tick);
    HOST_EXPECT((host_process_count - process_before) <= 1U);
}

static void HostRunPending(uint32_t start_tick, uint32_t limit)
{
    for (uint32_t iteration = 0U;
         (iteration < limit) &&
         StagedImageStorage_HasPendingWork();
         iteration++)
    {
        HostProcessOnce(start_tick + iteration);
    }

    HOST_EXPECT(!StagedImageStorage_HasPendingWork());
}

static void HostLoadRecord(
    StagedImageSlot slot,
    const uint8_t *record
)
{
    const uint32_t address =
        (uint32_t)slot * STAGED_IMAGE_SLOT_SIZE_BYTES;
    memcpy(
        &host_media[address],
        record,
        STAGED_IMAGE_MANIFEST_SIZE_BYTES
    );
}

static void HostPrepareSlot(
    StagedImageSlot slot,
    const StagedImageManifest *manifest
)
{
    HOST_EXPECT(
        StagedImageStorage_StartPrepare(
            slot,
            manifest,
            10U)
    );
    HostRunPending(10U, 1000U);

    StagedImageStorageSnapshot snapshot;
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase ==
                STAGED_IMAGE_PHASE_READY_FOR_DATA);
    HOST_EXPECT(snapshot.last_result ==
                STAGED_IMAGE_RESULT_SUCCESS);
}

static void HostWriteChunk(
    uint32_t offset,
    const uint8_t *data,
    size_t length
)
{
    HOST_EXPECT(
        StagedImageStorage_StartWrite(
            offset,
            data,
            length,
            100U + offset)
    );
    HostRunPending(100U + offset, 20U);
}

static void TestBlankAndReadFailureRecovery(void)
{
    StagedImageStorageSnapshot snapshot;
    StagedImageSlotInfo info;

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(host_read_count == 2U);
    HOST_EXPECT(host_operation_log_count == 0U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.empty_manifest_count == 2U);
    HOST_EXPECT(snapshot.valid_manifest_count == 0U);
    HOST_EXPECT(snapshot.newest_slot == STAGED_IMAGE_SLOT_NONE);
    HOST_EXPECT(snapshot.next_generation == 1U);
    HOST_EXPECT(StagedImageStorage_GetSlot(
        STAGED_IMAGE_SLOT_A,
        &info));
    HOST_EXPECT(!info.manifest_valid);
    HOST_EXPECT(!StagedImageStorage_GetSlot(
        STAGED_IMAGE_SLOT_NONE,
        &info));
    HOST_EXPECT(!StagedImageStorage_GetSlot(
        STAGED_IMAGE_SLOT_A,
        NULL));
    HOST_EXPECT(!StagedImageStorage_GetSnapshot(NULL));

    HostReset();
    host_fail_read_number = 1U;
    HOST_EXPECT(!StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.recovery_io_failures == 1U);
    HOST_EXPECT(host_operation_log_count == 0U);

    HostReset();
    host_fail_read_number = 2U;
    HOST_EXPECT(!StagedImageStorage_Init());
    HOST_EXPECT(host_read_count == 2U);
    HOST_EXPECT(host_operation_log_count == 0U);
}

static void TestManifestRecoveryAndGenerationOrdering(void)
{
    uint8_t record_a[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    uint8_t record_b[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    const StagedImageManifest manifest =
        HostMakeManifest(1234U, 0x12345678UL);
    StagedImageStorageSnapshot snapshot;
    StagedImageSlotInfo info;

    HostReset();
    HostBuildRecord(STAGED_IMAGE_SLOT_A, 5U, &manifest, record_a);
    HostLoadRecord(STAGED_IMAGE_SLOT_A, record_a);
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_GetSlot(
        STAGED_IMAGE_SLOT_A,
        &info));
    HOST_EXPECT(info.manifest_valid);
    HOST_EXPECT(info.generation == 5U);
    HOST_EXPECT(info.manifest.target_id == manifest.target_id);
    HOST_EXPECT(info.manifest.image_length == manifest.image_length);
    HOST_EXPECT(memcmp(
        info.manifest.image_sha256,
        manifest.image_sha256,
        STAGED_IMAGE_SHA256_LENGTH) == 0);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.newest_slot == STAGED_IMAGE_SLOT_A);
    HOST_EXPECT(snapshot.newest_generation == 5U);
    HOST_EXPECT(snapshot.next_generation == 6U);
    HOST_EXPECT(host_operation_log_count == 0U);

    HostReset();
    HostBuildRecord(
        STAGED_IMAGE_SLOT_A,
        UINT32_MAX,
        &manifest,
        record_a
    );
    HostBuildRecord(STAGED_IMAGE_SLOT_B, 0U, &manifest, record_b);
    HostLoadRecord(STAGED_IMAGE_SLOT_A, record_a);
    HostLoadRecord(STAGED_IMAGE_SLOT_B, record_b);
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.newest_slot == STAGED_IMAGE_SLOT_B);
    HOST_EXPECT(snapshot.next_generation == 1U);

    HostReset();
    HostBuildRecord(STAGED_IMAGE_SLOT_A, 7U, &manifest, record_a);
    HostBuildRecord(STAGED_IMAGE_SLOT_B, 7U, &manifest, record_b);
    HostLoadRecord(STAGED_IMAGE_SLOT_A, record_a);
    HostLoadRecord(STAGED_IMAGE_SLOT_B, record_b);
    HOST_EXPECT(!StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.recovery_conflict);
    HOST_EXPECT(snapshot.last_result ==
                STAGED_IMAGE_RESULT_RECOVERY_CONFLICT);

    HostReset();
    HostBuildRecord(STAGED_IMAGE_SLOT_A, 0U, &manifest, record_a);
    HostBuildRecord(
        STAGED_IMAGE_SLOT_B,
        0x80000000UL,
        &manifest,
        record_b
    );
    HostLoadRecord(STAGED_IMAGE_SLOT_A, record_a);
    HostLoadRecord(STAGED_IMAGE_SLOT_B, record_b);
    HOST_EXPECT(!StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.recovery_conflict);
}

static void HostRecalculateMetadataCrc(uint8_t *record)
{
    HostWriteU32(&record[248], HostCalculateCrc32(record, 248U));
}

static void TestMalformedManifestRejection(void)
{
    uint8_t valid[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    uint8_t record[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    const StagedImageManifest manifest =
        HostMakeManifest(1024U, 0x11223344UL);
    StagedImageStorageSnapshot snapshot;

    HostBuildRecord(STAGED_IMAGE_SLOT_A, 1U, &manifest, valid);

    for (uint8_t case_index = 0U; case_index < 13U; case_index++)
    {
        HostReset();
        memcpy(record, valid, sizeof(record));

        switch (case_index)
        {
            case 0U:
                record[252] = 0xFFU;
                break;

            case 1U:
                record[0] ^= 1U;
                break;

            case 2U:
                HostWriteU16(&record[4], 2U);
                break;

            case 3U:
                HostWriteU16(&record[6], 128U);
                break;

            case 4U:
                record[8] = 1U;
                break;

            case 5U:
                record[11] = 0U;
                break;

            case 6U:
                record[128] = 0U;
                break;

            case 7U:
                record[248] ^= 1U;
                break;

            case 8U:
                record[9] = 0U;
                HostRecalculateMetadataCrc(record);
                break;

            case 9U:
                HostWriteU32(&record[16], 0U);
                HostRecalculateMetadataCrc(record);
                break;

            case 10U:
                HostWriteU32(&record[20], 0U);
                HostRecalculateMetadataCrc(record);
                break;

            case 11U:
                HostWriteU32(&record[24], 0U);
                HostRecalculateMetadataCrc(record);
                break;

            case 12U:
            default:
                HostWriteU32(
                    &record[24],
                    STAGED_IMAGE_MAX_LENGTH_BYTES + 1U
                );
                HostRecalculateMetadataCrc(record);
                break;
        }

        HostLoadRecord(STAGED_IMAGE_SLOT_A, record);
        HOST_EXPECT(StagedImageStorage_Init());
        HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
        HOST_EXPECT(snapshot.valid_manifest_count == 0U);
        HOST_EXPECT(snapshot.newest_slot == STAGED_IMAGE_SLOT_NONE);
        HOST_EXPECT(host_operation_log_count == 0U);
    }
}

static void TestPreparationBoundsAndPreservation(void)
{
    uint8_t record[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    StagedImageManifest manifest = HostMakeManifest(1U, 0U);
    StagedImageStorageSnapshot snapshot;

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HOST_EXPECT(host_operation_log_count == 2U);
    HOST_EXPECT(host_operation_log[0].operation ==
                HOST_NOR_OPERATION_ERASE);
    HOST_EXPECT(host_operation_log[0].address == 0U);
    HOST_EXPECT(host_operation_log[1].address == 0x1000U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.sectors_erased == 2U);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    manifest.image_length = STAGED_IMAGE_MAX_LENGTH_BYTES;
    HostPrepareSlot(STAGED_IMAGE_SLOT_B, &manifest);
    HOST_EXPECT(host_operation_log_count == 128U);
    HOST_EXPECT(host_operation_log[0].address == 0x080000U);
    HOST_EXPECT(host_operation_log[127].address == 0x0FF000U);
    HOST_EXPECT(
        host_operation_log[127].address < HOST_MEDIA_SIZE
    );

    HostReset();
    manifest = HostMakeManifest(32U, 0U);
    HostBuildRecord(STAGED_IMAGE_SLOT_A, 9U, &manifest, record);
    HostLoadRecord(STAGED_IMAGE_SLOT_A, record);
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(
        !StagedImageStorage_StartPrepare(
            STAGED_IMAGE_SLOT_A,
            &manifest,
            0U)
    );
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.last_result ==
                STAGED_IMAGE_RESULT_PRESERVE_NEWEST);
    HOST_EXPECT(
        StagedImageStorage_StartPrepare(
            STAGED_IMAGE_SLOT_B,
            &manifest,
            0U)
    );
    HOST_EXPECT(StagedImageStorage_RequestAbort());

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    manifest.image_length = 0U;
    HOST_EXPECT(!StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_A,
        &manifest,
        0U));
    manifest.image_length =
        STAGED_IMAGE_MAX_LENGTH_BYTES + 1U;
    HOST_EXPECT(!StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_A,
        &manifest,
        0U));
    manifest.image_length = 1U;
    manifest.signature_algorithm = 0U;
    HOST_EXPECT(!StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_A,
        &manifest,
        0U));
    HOST_EXPECT(!StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_NONE,
        &manifest,
        0U));
    HOST_EXPECT(!StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_A,
        NULL,
        0U));
}

static void TestSequentialWriteAndSuccessfulFinalize(void)
{
    uint8_t image[300];
    uint8_t source[256];
    uint8_t complete_record[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    StagedImageStorageSnapshot snapshot;
    StagedImageSlotInfo info;

    for (size_t index = 0U; index < sizeof(image); index++)
    {
        image[index] = (uint8_t)(index ^ 0xA5U);
    }

    StagedImageManifest manifest = HostMakeManifest(
        sizeof(image),
        HostCalculateCrc32(image, sizeof(image))
    );

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);

    HOST_EXPECT(!StagedImageStorage_StartWrite(
        1U,
        image,
        1U,
        0U));
    HOST_EXPECT(!StagedImageStorage_StartWrite(
        0U,
        NULL,
        1U,
        0U));
    HOST_EXPECT(!StagedImageStorage_StartWrite(
        0U,
        image,
        0U,
        0U));

    memcpy(source, image, 100U);
    HOST_EXPECT(StagedImageStorage_StartWrite(
        0U,
        source,
        100U,
        0U));
    memset(source, 0U, 100U);
    HOST_EXPECT(!StagedImageStorage_StartWrite(
        0U,
        image,
        1U,
        0U));
    HostRunPending(0U, 20U);
    HOST_EXPECT(memcmp(&host_media[0x1000U], image, 100U) == 0);

    HOST_EXPECT(!StagedImageStorage_StartWrite(
        100U,
        &image[100],
        200U,
        0U));
    HOST_EXPECT(!StagedImageStorage_StartWrite(
        100U,
        &image[100],
        NOR_FLASH_DEVICE_PAGE_SIZE + 1U,
        0U));
    HostWriteChunk(100U, &image[100], 156U);
    HostWriteChunk(256U, &image[256], 44U);

    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.received_length == sizeof(image));
    HOST_EXPECT(snapshot.running_crc32 == manifest.image_crc32);
    HOST_EXPECT(snapshot.bytes_written == 2U);
    HOST_EXPECT(!StagedImageStorage_StartWrite(
        sizeof(image),
        image,
        1U,
        0U));

    HOST_EXPECT(StagedImageStorage_StartFinalize(1000U));
    HostRunPending(1000U, 30U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_IDLE);
    HOST_EXPECT(snapshot.last_result == STAGED_IMAGE_RESULT_SUCCESS);
    HOST_EXPECT(snapshot.newest_slot == STAGED_IMAGE_SLOT_A);
    HOST_EXPECT(snapshot.newest_generation == 1U);
    HOST_EXPECT(host_operation_log_count == 7U);
    HOST_EXPECT(host_operation_log[5].operation ==
                HOST_NOR_OPERATION_PROGRAM);
    HOST_EXPECT(host_operation_log[5].address == 0U);
    HOST_EXPECT(host_operation_log[5].length == 252U);
    HOST_EXPECT(host_operation_log[6].address == 252U);
    HOST_EXPECT(host_operation_log[6].length == 4U);
    HOST_EXPECT(memcmp(&host_media[0], "SIM1", 4U) == 0);
    HOST_EXPECT(memcmp(&host_media[252], "CMIT", 4U) == 0);
    HOST_EXPECT(HostReadU32(&host_media[24]) == sizeof(image));
    HOST_EXPECT(HostReadU32(&host_media[28]) == manifest.image_crc32);
    HOST_EXPECT(
        HostReadU32(&host_media[248]) ==
        HostCalculateCrc32(host_media, 248U)
    );
    HOST_EXPECT(StagedImageStorage_GetSlot(
        STAGED_IMAGE_SLOT_A,
        &info));
    HOST_EXPECT(info.manifest_valid);
    HOST_EXPECT(info.generation == 1U);
    HOST_EXPECT(info.manifest.image_crc32 == manifest.image_crc32);

    memcpy(complete_record, host_media, sizeof(complete_record));
    HostResetNorState();
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_GetSlot(
        STAGED_IMAGE_SLOT_A,
        &info));
    HOST_EXPECT(info.manifest_valid);
    HOST_EXPECT(memcmp(host_media, complete_record,
                       sizeof(complete_record)) == 0);
    HOST_EXPECT(host_operation_log_count == 0U);
}

static void TestCrcAndMediaFailures(void)
{
    const uint8_t image[4] = {1U, 2U, 3U, 4U};
    StagedImageStorageSnapshot snapshot;
    StagedImageManifest manifest = HostMakeManifest(
        sizeof(image),
        HostCalculateCrc32(image, sizeof(image))
    );

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HOST_EXPECT(!StagedImageStorage_StartFinalize(0U));
    HOST_EXPECT(host_operation_log_count == 2U);
    HostWriteChunk(0U, image, sizeof(image));
    manifest.image_crc32 ^= 1U;

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HostWriteChunk(0U, image, sizeof(image));
    const size_t operations_before = host_operation_log_count;
    HOST_EXPECT(!StagedImageStorage_StartFinalize(0U));
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_FAILED);
    HOST_EXPECT(snapshot.last_result ==
                STAGED_IMAGE_RESULT_CRC_MISMATCH);
    HOST_EXPECT(host_operation_log_count == operations_before);

    manifest.image_crc32 = HostCalculateCrc32(image, sizeof(image));
    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_A,
        &manifest,
        0U));
    HostProcessOnce(0U);
    host_fail_next_operation = true;
    HostRunPending(0U, 20U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_FAILED);
    HOST_EXPECT(!snapshot.ready);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HOST_EXPECT(StagedImageStorage_StartWrite(
        0U,
        image,
        sizeof(image),
        0U));
    HostProcessOnce(0U);
    host_fail_next_operation = true;
    HostRunPending(0U, 20U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.received_length == 0U);
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_FAILED);
}

static void TestFinalizeFailureAndPowerPrefixes(void)
{
    const uint8_t image[4] = {5U, 6U, 7U, 8U};
    uint8_t valid_record[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    StagedImageStorageSnapshot snapshot;
    StagedImageSlotInfo info;
    const StagedImageManifest manifest = HostMakeManifest(
        sizeof(image),
        HostCalculateCrc32(image, sizeof(image))
    );

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HostWriteChunk(0U, image, sizeof(image));
    HOST_EXPECT(StagedImageStorage_StartFinalize(0U));
    HostProcessOnce(0U);
    host_fail_next_operation = true;
    HostRunPending(0U, 20U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_FAILED);
    HOST_EXPECT(memcmp(&host_media[252], "\xFF\xFF\xFF\xFF", 4U) == 0);

    HostReset();
    HostBuildRecord(STAGED_IMAGE_SLOT_A, 10U, &manifest, valid_record);
    HostLoadRecord(STAGED_IMAGE_SLOT_A, valid_record);
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_B, &manifest);
    HostWriteChunk(0U, image, sizeof(image));
    HOST_EXPECT(StagedImageStorage_StartFinalize(0U));
    HostProcessOnce(0U);
    HostProcessOnce(1U);
    HostProcessOnce(2U);
    HostProcessOnce(3U);
    host_fail_next_operation = true;
    HostRunPending(3U, 20U);
    HOST_EXPECT(memcmp(host_media, valid_record,
                       sizeof(valid_record)) == 0);
    HOST_EXPECT(StagedImageStorage_GetSlot(
        STAGED_IMAGE_SLOT_A,
        &info));
    HOST_EXPECT(info.manifest_valid);
    HOST_EXPECT(info.generation == 10U);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HostWriteChunk(0U, image, sizeof(image));
    HOST_EXPECT(StagedImageStorage_StartFinalize(0U));
    HostProcessOnce(0U);
    HostProcessOnce(1U);
    HostProcessOnce(2U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase ==
                STAGED_IMAGE_PHASE_FINALIZE_COMMIT);
    HostProcessOnce(3U);
    host_fail_next_operation = true;
    HostRunPending(3U, 20U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_FAILED);
    HOST_EXPECT(memcmp(&host_media[252], "\xFF\xFF\xFF\xFF", 4U) == 0);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HostWriteChunk(0U, image, sizeof(image));
    HOST_EXPECT(StagedImageStorage_StartFinalize(0U));
    HostRunPending(0U, 30U);
    memcpy(valid_record, host_media, sizeof(valid_record));

    for (size_t prefix = 0U;
         prefix <= sizeof(valid_record);
         prefix++)
    {
        HostReset();
        memcpy(host_media, valid_record, prefix);
        HOST_EXPECT(StagedImageStorage_Init());
        HOST_EXPECT(StagedImageStorage_GetSlot(
            STAGED_IMAGE_SLOT_A,
            &info));
        HOST_EXPECT(info.manifest_valid ==
                    (prefix == sizeof(valid_record)));
        HOST_EXPECT(host_operation_log_count == 0U);
    }
}

static void TestCooperativeAbort(void)
{
    const uint8_t image[4] = {9U, 10U, 11U, 12U};
    const StagedImageManifest manifest = HostMakeManifest(
        sizeof(image),
        HostCalculateCrc32(image, sizeof(image))
    );
    StagedImageStorageSnapshot snapshot;

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_A,
        &manifest,
        0U));
    HOST_EXPECT(StagedImageStorage_RequestAbort());
    HOST_EXPECT(host_operation_log_count == 0U);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_IDLE);
    HOST_EXPECT(snapshot.last_result == STAGED_IMAGE_RESULT_ABORTED);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_A,
        &manifest,
        0U));
    HostProcessOnce(0U);
    HOST_EXPECT(NorFlashDevice_IsBusy());
    HOST_EXPECT(StagedImageStorage_RequestAbort());
    HostRunPending(0U, 20U);
    HOST_EXPECT(host_operation_log_count == 1U);
    HOST_EXPECT(memcmp(&host_media[252], "\xFF\xFF\xFF\xFF", 4U) == 0);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HOST_EXPECT(StagedImageStorage_RequestAbort());
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_IDLE);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HOST_EXPECT(StagedImageStorage_StartWrite(
        0U,
        image,
        sizeof(image),
        0U));
    HOST_EXPECT(StagedImageStorage_RequestAbort());
    HOST_EXPECT(host_operation_log_count == 2U);

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());
    HostPrepareSlot(STAGED_IMAGE_SLOT_A, &manifest);
    HostWriteChunk(0U, image, sizeof(image));
    HOST_EXPECT(StagedImageStorage_StartFinalize(0U));
    HostProcessOnce(0U);
    HOST_EXPECT(StagedImageStorage_RequestAbort());
    HostRunPending(0U, 20U);
    HOST_EXPECT(host_operation_log_count == 4U);
    HOST_EXPECT(memcmp(&host_media[252],
                       "\xFF\xFF\xFF\xFF", 4U) == 0);
    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase == STAGED_IMAGE_PHASE_IDLE);
    HOST_EXPECT(snapshot.last_result == STAGED_IMAGE_RESULT_ABORTED);
    HOST_EXPECT(!StagedImageStorage_RequestAbort());
}

static void TestCounterSaturationAndStrings(void)
{
    StagedImageStorageSnapshot snapshot;

    HostReset();
    HOST_EXPECT(StagedImageStorage_Init());

    for (uint8_t index = 0U; index < 5U; index++)
    {
        HOST_EXPECT(!StagedImageStorage_StartPrepare(
            STAGED_IMAGE_SLOT_NONE,
            NULL,
            0U));
    }

    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.invalid_request_count == 2U);
    HOST_EXPECT(strcmp(
        StagedImageStorage_SlotToString(STAGED_IMAGE_SLOT_A),
        "A") == 0);
    HOST_EXPECT(strcmp(
        StagedImageStorage_PhaseToString(
            STAGED_IMAGE_PHASE_FINALIZE_COMMIT),
        "FINALIZE_COMMIT") == 0);
    HOST_EXPECT(strcmp(
        StagedImageStorage_ResultToString(
            STAGED_IMAGE_RESULT_ABORTED),
        "ABORTED") == 0);
    HOST_EXPECT(strcmp(
        StagedImageStorage_ResultToString(
            (StagedImageResult)99),
        "NONE") == 0);
}

static void TestReadLeaseExclusion(void)
{
    uint8_t record[STAGED_IMAGE_MANIFEST_SIZE_BYTES];
    const StagedImageManifest manifest =
        HostMakeManifest(123U, 0x11223344UL);
    StagedImageStorageSnapshot snapshot;
    uint32_t address = 0U;
    uint32_t length = 0U;

    HostReset();
    HostBuildRecord(STAGED_IMAGE_SLOT_A, 4U, &manifest, record);
    HostLoadRecord(STAGED_IMAGE_SLOT_A, record);
    HOST_EXPECT(StagedImageStorage_Init());
    HOST_EXPECT(StagedImageStorage_AcquireReadLease(
        STAGED_IMAGE_SLOT_A));
    HOST_EXPECT(StagedImageStorage_IsReadLeaseHeld(
        STAGED_IMAGE_SLOT_A));
    HOST_EXPECT(!StagedImageStorage_IsReadLeaseHeld(
        STAGED_IMAGE_SLOT_B));
    HOST_EXPECT(StagedImageStorage_GetLeasedImageRange(
        STAGED_IMAGE_SLOT_A,
        &address,
        &length));
    HOST_EXPECT(address == STAGED_IMAGE_DATA_OFFSET_BYTES);
    HOST_EXPECT(length == manifest.image_length);
    HOST_EXPECT(!StagedImageStorage_GetLeasedImageRange(
        STAGED_IMAGE_SLOT_B,
        &address,
        &length));
    HOST_EXPECT(!StagedImageStorage_AcquireReadLease(
        STAGED_IMAGE_SLOT_B));
    HOST_EXPECT(!StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_B,
        &manifest,
        0U));
    HOST_EXPECT(!StagedImageStorage_ReleaseReadLease(
        STAGED_IMAGE_SLOT_B));
    HOST_EXPECT(StagedImageStorage_ReleaseReadLease(
        STAGED_IMAGE_SLOT_A));
    HOST_EXPECT(!StagedImageStorage_IsReadLeaseHeld(
        STAGED_IMAGE_SLOT_A));
    HOST_EXPECT(!StagedImageStorage_ReleaseReadLease(
        STAGED_IMAGE_SLOT_A));

    HOST_EXPECT(StagedImageStorage_StartPrepare(
        STAGED_IMAGE_SLOT_B,
        &manifest,
        0U));
    HOST_EXPECT(!StagedImageStorage_AcquireReadLease(
        STAGED_IMAGE_SLOT_A));
    HOST_EXPECT(StagedImageStorage_RequestAbort());
    HostRunPending(0U, 20U);

    HOST_EXPECT(StagedImageStorage_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.read_lease_active);
    HOST_EXPECT(snapshot.read_lease_slot == STAGED_IMAGE_SLOT_NONE);
    HOST_EXPECT(snapshot.read_lease_requests == 2U);
    HOST_EXPECT(snapshot.successful_read_leases == 1U);
    HOST_EXPECT(snapshot.read_lease_rejections == 2U);
    HOST_EXPECT(snapshot.read_lease_releases == 1U);
}

int main(void)
{
    TestBlankAndReadFailureRecovery();
    TestManifestRecoveryAndGenerationOrdering();
    TestMalformedManifestRejection();
    TestPreparationBoundsAndPreservation();
    TestSequentialWriteAndSuccessfulFinalize();
    TestCrcAndMediaFailures();
    TestFinalizeFailureAndPowerPrefixes();
    TestCooperativeAbort();
    TestCounterSaturationAndStrings();
    TestReadLeaseExclusion();

    if (host_failure_count != 0U)
    {
        (void)printf(
            "Staged image storage host tests: FAIL "
            "assertions=%lu failures=%lu\n",
            (unsigned long)host_assertion_count,
            (unsigned long)host_failure_count
        );
        return 1;
    }

    (void)printf(
        "Staged image storage host tests: PASS assertions=%lu\n",
        (unsigned long)host_assertion_count
    );
    return 0;
}
