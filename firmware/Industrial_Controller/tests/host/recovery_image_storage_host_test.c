/**
 * @file recovery_image_storage_host_test.c
 * @brief Exercises exact recovery layout, commit-last power loss, and I/O faults.
 */

#include "recovery_image_storage.h"

#include "nor_flash_device.h"
#include "sha256.h"
#include "signed_image_verifier.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t recovery_media[RECOVERY_IMAGE_SLOT_SIZE_BYTES];
static uint8_t source_image[RECOVERY_IMAGE_MAX_LENGTH_BYTES];
static uint8_t pending_data[NOR_FLASH_DEVICE_PAGE_SIZE];
static NorFlashDeviceSnapshot nor_snapshot;
static bool pending_operation;
static bool pending_is_erase;
static uint32_t pending_address;
static size_t pending_length;
static bool fail_next_start;
static bool fail_next_completion;
static bool corrupt_next_read;
static uint32_t source_reads;
static uint32_t fail_source_read;
static size_t maximum_source_read;
static uint32_t assertion_count;

#define EXPECT(condition)                                                    \
    do                                                                       \
    {                                                                        \
        assertion_count++;                                                   \
        if (!(condition))                                                    \
        {                                                                    \
            (void)fprintf(stderr,                                            \
                          "FAIL %s:%d: %s\n",                              \
                          __FILE__,                                          \
                          __LINE__,                                          \
                          #condition);                                       \
            return false;                                                    \
        }                                                                    \
    } while (0)

static uint32_t CalculateCrc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t index = 0U; index < length; index++)
    {
        crc ^= data[index];
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            const uint32_t mask = (uint32_t)(0U - (crc & 1U));
            crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

static uint32_t ReadU32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8U) |
           ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static void WriteU32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U);
    data[3] = (uint8_t)(value >> 24U);
}

static size_t MediaOffset(uint32_t address)
{
    return (size_t)(address - RECOVERY_IMAGE_SLOT_BASE_ADDRESS);
}

static bool AddressInRecovery(uint32_t address, size_t length)
{
    return (address >= RECOVERY_IMAGE_SLOT_BASE_ADDRESS) &&
           (address < RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
                      RECOVERY_IMAGE_SLOT_SIZE_BYTES) &&
           (length <= (size_t)(RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
                              RECOVERY_IMAGE_SLOT_SIZE_BYTES - address));
}

static void ResetNor(bool erase_media)
{
    if (erase_media)
    {
        memset(recovery_media, 0xFF, sizeof(recovery_media));
    }
    memset(&nor_snapshot, 0, sizeof(nor_snapshot));
    nor_snapshot.initialized = true;
    nor_snapshot.ready = true;
    nor_snapshot.phase = NOR_FLASH_PHASE_IDLE;
    pending_operation = false;
    pending_is_erase = false;
    pending_address = 0U;
    pending_length = 0U;
    memset(pending_data, 0, sizeof(pending_data));
    fail_next_start = false;
    fail_next_completion = false;
    corrupt_next_read = false;
    source_reads = 0U;
    fail_source_read = 0U;
    maximum_source_read = 0U;
}

bool NorFlashDevice_GetSnapshot(NorFlashDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = nor_snapshot;
    return true;
}

bool NorFlashDevice_Read(uint32_t address, uint8_t *data, size_t length)
{
    if ((data == NULL) || (length == 0U) ||
        (length > NOR_FLASH_DEVICE_PAGE_SIZE) || pending_operation ||
        !AddressInRecovery(address, length))
    {
        return false;
    }
    memcpy(data, &recovery_media[MediaOffset(address)], length);
    if (corrupt_next_read)
    {
        data[0] ^= 1U;
        corrupt_next_read = false;
    }
    return true;
}

bool NorFlashDevice_StartSectorErase(uint32_t address, uint32_t now_ms)
{
    (void)now_ms;
    if (fail_next_start || pending_operation ||
        ((address & (NOR_FLASH_DEVICE_SECTOR_SIZE - 1U)) != 0U) ||
        !AddressInRecovery(address, NOR_FLASH_DEVICE_SECTOR_SIZE))
    {
        fail_next_start = false;
        return false;
    }
    pending_operation = true;
    pending_is_erase = true;
    pending_address = address;
    pending_length = NOR_FLASH_DEVICE_SECTOR_SIZE;
    nor_snapshot.operation = NOR_FLASH_OPERATION_SECTOR_ERASE;
    nor_snapshot.phase = NOR_FLASH_PHASE_ISSUE_ERASE;
    nor_snapshot.last_result = NOR_FLASH_RESULT_IN_PROGRESS;
    return true;
}

bool NorFlashDevice_StartPageProgram(
    uint32_t address,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    (void)now_ms;
    if (fail_next_start || pending_operation || (data == NULL) ||
        (length == 0U) || (length > NOR_FLASH_DEVICE_PAGE_SIZE) ||
        (((address & 0xFFU) + length) > NOR_FLASH_DEVICE_PAGE_SIZE) ||
        !AddressInRecovery(address, length))
    {
        fail_next_start = false;
        return false;
    }
    pending_operation = true;
    pending_is_erase = false;
    pending_address = address;
    pending_length = length;
    memcpy(pending_data, data, length);
    nor_snapshot.operation = NOR_FLASH_OPERATION_PAGE_PROGRAM;
    nor_snapshot.phase = NOR_FLASH_PHASE_ISSUE_PROGRAM;
    nor_snapshot.last_result = NOR_FLASH_RESULT_IN_PROGRESS;
    return true;
}

void NorFlashDevice_Process(uint32_t now_ms)
{
    (void)now_ms;
    if (!pending_operation)
    {
        return;
    }
    if (fail_next_completion)
    {
        fail_next_completion = false;
        nor_snapshot.last_result = NOR_FLASH_RESULT_TRANSPORT_ERROR;
    }
    else if (pending_is_erase)
    {
        memset(&recovery_media[MediaOffset(pending_address)],
               0xFF,
               pending_length);
        nor_snapshot.successful_sector_erases++;
        nor_snapshot.last_result = NOR_FLASH_RESULT_SUCCESS;
    }
    else
    {
        for (size_t index = 0U; index < pending_length; index++)
        {
            recovery_media[MediaOffset(pending_address) + index] &=
                pending_data[index];
        }
        nor_snapshot.successful_page_programs++;
        nor_snapshot.last_result = NOR_FLASH_RESULT_SUCCESS;
    }
    pending_operation = false;
    nor_snapshot.operation = NOR_FLASH_OPERATION_NONE;
    nor_snapshot.phase = NOR_FLASH_PHASE_IDLE;
}

bool NorFlashDevice_IsBusy(void)
{
    return pending_operation;
}

static bool ReadSource(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
)
{
    const uint32_t declared_length = *(const uint32_t *)context;
    source_reads++;
    if (length > maximum_source_read)
    {
        maximum_source_read = length;
    }
    if ((source_reads == fail_source_read) || (data == NULL) ||
        (offset > declared_length) ||
        (length > (size_t)(declared_length - offset)))
    {
        return false;
    }
    memcpy(data, &source_image[offset], length);
    return true;
}

static StagedImageManifest Manifest(uint32_t length)
{
    StagedImageManifest manifest;
    memset(&manifest, 0, sizeof(manifest));
    for (uint32_t offset = 0U; offset < length; offset++)
    {
        source_image[offset] = (uint8_t)(0x3DU + offset * 17U);
    }
    manifest.signature_algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
    manifest.signing_key_id = 2U;
    manifest.firmware_version = 22U;
    manifest.target_id = 1U;
    manifest.image_length = length;
    manifest.image_crc32 = CalculateCrc32(source_image, length);
    if (!Sha256_Compute(source_image, length, manifest.image_sha256))
    {
        (void)fprintf(stderr, "SHA fixture failure\n");
    }
    for (size_t index = 0U; index < sizeof(manifest.signature); index++)
    {
        manifest.signature[index] = (uint8_t)(0x80U + index);
    }
    source_reads = 0U;
    fail_source_read = 0U;
    maximum_source_read = 0U;
    return manifest;
}

static RecoveryImageStorageSnapshot Snapshot(void)
{
    RecoveryImageStorageSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    if (!RecoveryImageStorage_GetSnapshot(&snapshot))
    {
        (void)fprintf(stderr, "Snapshot failure\n");
    }
    return snapshot;
}

static RecoveryImageStorageSnapshot Run(uint32_t limit)
{
    RecoveryImageStorageSnapshot snapshot = Snapshot();
    for (uint32_t step = 0U;
         (step < limit) &&
         (snapshot.state != RECOVERY_IMAGE_STATE_COMPLETE) &&
         (snapshot.state != RECOVERY_IMAGE_STATE_FAILED);
         step++)
    {
        RecoveryImageStorage_Process(step);
        snapshot = Snapshot();
    }
    return snapshot;
}

static bool ManifestEqual(
    const StagedImageManifest *left,
    const StagedImageManifest *right
)
{
    return memcmp(left, right, sizeof(*left)) == 0;
}

static bool TestCreateExactLayoutAndReboot(void)
{
    const uint32_t length = 300U;
    const uint32_t generation = 0x12345678UL;
    const StagedImageManifest manifest = Manifest(length);

    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(Snapshot().last_result == RECOVERY_IMAGE_RESULT_READY_EMPTY);
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest,
        generation,
        ReadSource,
        (void *)&length,
        UINT32_MAX - 4U));
    EXPECT(!RecoveryImageStorage_StartCreate(
        &manifest,
        generation,
        ReadSource,
        (void *)&length,
        0U));
    const RecoveryImageStorageSnapshot snapshot = Run(40U);
    EXPECT(snapshot.state == RECOVERY_IMAGE_STATE_COMPLETE);
    EXPECT(snapshot.last_result == RECOVERY_IMAGE_RESULT_SUCCESS);
    EXPECT(snapshot.sectors_erased == 2U);
    EXPECT(snapshot.pages_programmed == 2U);
    EXPECT(snapshot.page_program_requests == 4U);
    EXPECT(snapshot.bytes_copied == length);
    EXPECT(maximum_source_read <= NOR_FLASH_DEVICE_PAGE_SIZE);
    EXPECT(memcmp(&recovery_media[RECOVERY_IMAGE_DATA_OFFSET_BYTES],
                  source_image,
                  length) == 0);
    EXPECT(memcmp(recovery_media, "RCV1", 4U) == 0);
    EXPECT(recovery_media[4] == 1U && recovery_media[5] == 0U);
    EXPECT(recovery_media[6] == 0U && recovery_media[7] == 1U);
    EXPECT(ReadU32(&recovery_media[8]) == generation);
    EXPECT(ReadU32(&recovery_media[16]) == manifest.firmware_version);
    EXPECT(ReadU32(&recovery_media[20]) == manifest.target_id);
    EXPECT(ReadU32(&recovery_media[24]) == manifest.image_length);
    EXPECT(ReadU32(&recovery_media[28]) == manifest.image_crc32);
    EXPECT(memcmp(&recovery_media[252], "CMIT", 4U) == 0);

    StagedImageManifest loaded;
    uint32_t loaded_generation = 0U;
    EXPECT(RecoveryImageStorage_GetManifest(&loaded, &loaded_generation));
    EXPECT(loaded_generation == generation);
    EXPECT(ManifestEqual(&loaded, &manifest));

    ResetNor(false);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(Snapshot().last_result == RECOVERY_IMAGE_RESULT_READY_VALID);
    EXPECT(RecoveryImageStorage_GetManifest(&loaded, &loaded_generation));
    EXPECT(ManifestEqual(&loaded, &manifest));
    uint8_t readback[32];
    EXPECT(RecoveryImageStorage_Read(7U, readback, sizeof(readback)));
    EXPECT(memcmp(readback, &source_image[7], sizeof(readback)) == 0);
    return true;
}

static bool TestManifestClassifications(void)
{
    uint8_t valid_record[RECOVERY_IMAGE_MANIFEST_SIZE_BYTES];
    const uint32_t length = 300U;
    const StagedImageManifest manifest = Manifest(length);

    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, 3U, ReadSource, (void *)&length, 0U));
    EXPECT(Run(40U).state == RECOVERY_IMAGE_STATE_COMPLETE);
    memcpy(valid_record, recovery_media, sizeof(valid_record));

    memcpy(recovery_media, valid_record, sizeof(valid_record));
    recovery_media[252] ^= 1U;
    ResetNor(false);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(Snapshot().last_result == RECOVERY_IMAGE_RESULT_UNCOMMITTED);
    EXPECT(!Snapshot().manifest_valid);

    memcpy(recovery_media, valid_record, sizeof(valid_record));
    recovery_media[128] = 1U;
    ResetNor(false);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(Snapshot().last_result == RECOVERY_IMAGE_RESULT_FORMAT_ERROR);

    memcpy(recovery_media, valid_record, sizeof(valid_record));
    recovery_media[16] ^= 1U;
    ResetNor(false);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(Snapshot().last_result == RECOVERY_IMAGE_RESULT_CRC_ERROR);

    memcpy(recovery_media, valid_record, sizeof(valid_record));
    recovery_media[13] = 0U;
    WriteU32(&recovery_media[248],
             CalculateCrc32(recovery_media, 248U));
    ResetNor(false);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(Snapshot().last_result == RECOVERY_IMAGE_RESULT_SEMANTIC_ERROR);
    return true;
}

static bool TestMaximumImageBounds(void)
{
    const uint32_t length = RECOVERY_IMAGE_MAX_LENGTH_BYTES;
    const StagedImageManifest manifest = Manifest(length);

    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest,
        UINT32_MAX,
        ReadSource,
        (void *)&length,
        UINT32_MAX - 10U));
    const RecoveryImageStorageSnapshot snapshot = Run(5000U);
    EXPECT(snapshot.state == RECOVERY_IMAGE_STATE_COMPLETE);
    EXPECT(snapshot.sectors_erased == 113U);
    EXPECT(snapshot.pages_programmed ==
           RECOVERY_IMAGE_MAX_LENGTH_BYTES / NOR_FLASH_DEVICE_PAGE_SIZE);
    EXPECT(snapshot.page_program_requests ==
           (RECOVERY_IMAGE_MAX_LENGTH_BYTES /
            NOR_FLASH_DEVICE_PAGE_SIZE) + 2U);
    EXPECT(snapshot.erase_end_address ==
           RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
           RECOVERY_IMAGE_DATA_OFFSET_BYTES +
           RECOVERY_IMAGE_MAX_LENGTH_BYTES);
    EXPECT(snapshot.erase_end_address <=
           RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
           RECOVERY_IMAGE_SLOT_SIZE_BYTES);
    EXPECT(memcmp(&recovery_media[RECOVERY_IMAGE_DATA_OFFSET_BYTES],
                  source_image,
                  length) == 0);
    return true;
}

static bool TestCommitLastAcrossEveryStep(void)
{
    const uint32_t length = 300U;
    const uint32_t generation = 11U;
    const StagedImageManifest manifest = Manifest(length);
    uint32_t completion_step = 0U;

    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, generation, ReadSource, (void *)&length, 0U));
    for (uint32_t step = 0U; step < 40U; step++)
    {
        RecoveryImageStorage_Process(step);
        if (Snapshot().state == RECOVERY_IMAGE_STATE_COMPLETE)
        {
            completion_step = step + 1U;
            break;
        }
    }
    EXPECT(completion_step != 0U);

    for (uint32_t cut = 0U; cut <= completion_step; cut++)
    {
        (void)Manifest(length);
        ResetNor(true);
        EXPECT(RecoveryImageStorage_Init());
        EXPECT(RecoveryImageStorage_StartCreate(
            &manifest, generation, ReadSource, (void *)&length, 0U));
        for (uint32_t step = 0U; step < cut; step++)
        {
            RecoveryImageStorage_Process(step);
        }
        const bool committed =
            memcmp(&recovery_media[252], "CMIT", 4U) == 0;

        ResetNor(false);
        EXPECT(RecoveryImageStorage_Init());
        StagedImageManifest loaded;
        uint32_t loaded_generation;
        EXPECT(RecoveryImageStorage_GetManifest(
                   &loaded,
                   &loaded_generation) == committed);
        if (committed)
        {
            EXPECT(ManifestEqual(&loaded, &manifest));
            EXPECT(loaded_generation == generation);
        }
        else
        {
            EXPECT(!Snapshot().manifest_valid);
        }
    }
    return true;
}

static bool TestFailures(void)
{
    const uint32_t length = 300U;
    StagedImageManifest manifest = Manifest(length);

    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    fail_next_start = true;
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, 1U, ReadSource, (void *)&length, 0U));
    EXPECT(Run(2U).last_result == RECOVERY_IMAGE_RESULT_MEDIA_FAILURE);

    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, 1U, ReadSource, (void *)&length, 0U));
    RecoveryImageStorage_Process(0U);
    fail_next_completion = true;
    EXPECT(Run(2U).last_result == RECOVERY_IMAGE_RESULT_MEDIA_FAILURE);

    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    fail_source_read = 1U;
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, 1U, ReadSource, (void *)&length, 0U));
    EXPECT(Run(10U).last_result == RECOVERY_IMAGE_RESULT_SOURCE_FAILURE);

    manifest = Manifest(length);
    manifest.image_crc32 ^= 1U;
    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, 1U, ReadSource, (void *)&length, 0U));
    EXPECT(Run(20U).last_result ==
           RECOVERY_IMAGE_RESULT_SOURCE_CRC_MISMATCH);

    manifest = Manifest(length);
    manifest.image_sha256[0] ^= 1U;
    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, 1U, ReadSource, (void *)&length, 0U));
    EXPECT(Run(20U).last_result ==
           RECOVERY_IMAGE_RESULT_SOURCE_SHA_MISMATCH);

    manifest = Manifest(length);
    ResetNor(true);
    EXPECT(RecoveryImageStorage_Init());
    EXPECT(RecoveryImageStorage_StartCreate(
        &manifest, 1U, ReadSource, (void *)&length, 0U));
    RecoveryImageStorageSnapshot snapshot = Snapshot();
    for (uint32_t step = 0U; step < 30U; step++)
    {
        if (snapshot.state == RECOVERY_IMAGE_STATE_VERIFYING_BODY)
        {
            corrupt_next_read = true;
            break;
        }
        RecoveryImageStorage_Process(step);
        snapshot = Snapshot();
    }
    EXPECT(Run(2U).last_result == RECOVERY_IMAGE_RESULT_VERIFICATION_FAILED);
    return true;
}

int main(void)
{
    if (!TestCreateExactLayoutAndReboot() ||
        !TestManifestClassifications() ||
        !TestMaximumImageBounds() ||
        !TestCommitLastAcrossEveryStep() ||
        !TestFailures())
    {
        return 1;
    }
    (void)printf("PASS recovery_image_storage assertions=%lu\n",
                 (unsigned long)assertion_count);
    return 0;
}
