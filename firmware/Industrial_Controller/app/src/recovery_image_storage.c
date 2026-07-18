/**
 * @file recovery_image_storage.c
 * @brief Implements commit-last external-NOR confirmed recovery storage.
 */

#include "recovery_image_storage.h"

#include "boot_policy.h"
#include "nor_flash_device.h"
#include "sha256.h"
#include "signed_image_verifier.h"

#include <limits.h>
#include <string.h>

#ifndef RECOVERY_IMAGE_STORAGE_COUNTER_MAX
#define RECOVERY_IMAGE_STORAGE_COUNTER_MAX UINT32_MAX
#endif

#define RECOVERY_FORMAT_VERSION 1U
#define RECOVERY_GENERATION_OFFSET 8U
#define RECOVERY_ALGORITHM_OFFSET 12U
#define RECOVERY_KEY_ID_OFFSET 13U
#define RECOVERY_RESERVED_SHORT_OFFSET 14U
#define RECOVERY_VERSION_OFFSET 16U
#define RECOVERY_TARGET_OFFSET 20U
#define RECOVERY_IMAGE_LENGTH_OFFSET 24U
#define RECOVERY_IMAGE_CRC_OFFSET 28U
#define RECOVERY_IMAGE_SHA_OFFSET 32U
#define RECOVERY_SIGNATURE_OFFSET 64U
#define RECOVERY_RESERVED_LONG_OFFSET 128U
#define RECOVERY_RESERVED_LONG_LENGTH 120U
#define RECOVERY_MANIFEST_CRC_OFFSET 248U
#define RECOVERY_COMMIT_OFFSET 252U
#define RECOVERY_MANIFEST_BODY_LENGTH 252U
#define RECOVERY_CRC_INPUT_LENGTH 248U
#define RECOVERY_CRC_INITIAL 0xFFFFFFFFUL

typedef enum
{
    RECOVERY_DECODE_EMPTY = 0,
    RECOVERY_DECODE_UNCOMMITTED,
    RECOVERY_DECODE_FORMAT_ERROR,
    RECOVERY_DECODE_CRC_ERROR,
    RECOVERY_DECODE_SEMANTIC_ERROR,
    RECOVERY_DECODE_VALID
} RecoveryDecodeResult;

static const uint8_t recovery_magic[4] = {'R', 'C', 'V', '1'};
static const uint8_t recovery_commit[4] = {'C', 'M', 'I', 'T'};

static RecoveryImageStorageSnapshot recovery_snapshot;
static StagedImageManifest committed_manifest;
static StagedImageManifest active_manifest;
static RecoveryImageSourceReadCallback active_source_read;
static void *active_source_context;
static Sha256Context recovery_sha256;
static uint32_t recovery_crc;
static uint32_t pending_copy_length;
static uint8_t manifest_record[RECOVERY_IMAGE_MANIFEST_SIZE_BYTES];
static uint8_t copy_buffer[NOR_FLASH_DEVICE_PAGE_SIZE];
static uint8_t verification_buffer[RECOVERY_IMAGE_MANIFEST_SIZE_BYTES];

_Static_assert(
    RECOVERY_MANIFEST_BODY_LENGTH == RECOVERY_COMMIT_OFFSET,
    "Recovery body must end at commit"
);
_Static_assert(
    RECOVERY_MANIFEST_CRC_OFFSET + sizeof(uint32_t) ==
        RECOVERY_MANIFEST_BODY_LENGTH,
    "Recovery CRC must end the body"
);
_Static_assert(
    RECOVERY_SIGNATURE_OFFSET + STAGED_IMAGE_SIGNATURE_LENGTH ==
        RECOVERY_RESERVED_LONG_OFFSET,
    "Recovery signature offset changed"
);
_Static_assert(
    NOR_FLASH_DEVICE_PAGE_SIZE == 256U,
    "Recovery copy buffer must match NOR page size"
);

static void RecoveryImageStorage_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)RECOVERY_IMAGE_STORAGE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void RecoveryImageStorage_Add(uint32_t *counter, size_t value)
{
    const uint32_t maximum =
        (uint32_t)RECOVERY_IMAGE_STORAGE_COUNTER_MAX;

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

static uint16_t RecoveryImageStorage_ReadU16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8U);
}

static uint32_t RecoveryImageStorage_ReadU32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8U) |
           ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static void RecoveryImageStorage_WriteU16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
}

static void RecoveryImageStorage_WriteU32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U);
    data[3] = (uint8_t)(value >> 24U);
}

static uint32_t RecoveryImageStorage_UpdateCrc32(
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
            const uint32_t mask = (uint32_t)(0U - (crc & 1U));
            crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
        }
    }
    return crc;
}

static uint32_t RecoveryImageStorage_CalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    return RecoveryImageStorage_UpdateCrc32(
        RECOVERY_CRC_INITIAL,
        data,
        length
    ) ^ RECOVERY_CRC_INITIAL;
}

static bool RecoveryImageStorage_IsUniform(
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

static bool RecoveryImageStorage_ManifestIsValid(
    const StagedImageManifest *manifest
)
{
    BootImageIdentity identity;

    if ((manifest == NULL) ||
        (manifest->signature_algorithm !=
         SIGNED_IMAGE_ALGORITHM_ED25519) ||
        (manifest->signing_key_id == 0U) ||
        (manifest->signing_key_id == 0xFFU) ||
        (manifest->image_length > RECOVERY_IMAGE_MAX_LENGTH_BYTES))
    {
        return false;
    }

    memset(&identity, 0, sizeof(identity));
    identity.product_id = manifest->target_id;
    identity.release_counter = manifest->firmware_version;
    identity.image_length = manifest->image_length;
    identity.image_crc32 = manifest->image_crc32;
    memcpy(identity.image_sha256,
           manifest->image_sha256,
           BOOT_IMAGE_SHA256_LENGTH);
    return BootPolicy_ImageIdentityIsValid(&identity);
}

static void RecoveryImageStorage_EncodeManifest(void)
{
    memset(manifest_record, 0, sizeof(manifest_record));
    memcpy(manifest_record, recovery_magic, sizeof(recovery_magic));
    RecoveryImageStorage_WriteU16(&manifest_record[4],
                                  RECOVERY_FORMAT_VERSION);
    RecoveryImageStorage_WriteU16(
        &manifest_record[6],
        RECOVERY_IMAGE_MANIFEST_SIZE_BYTES
    );
    RecoveryImageStorage_WriteU32(
        &manifest_record[RECOVERY_GENERATION_OFFSET],
        recovery_snapshot.generation
    );
    manifest_record[RECOVERY_ALGORITHM_OFFSET] =
        active_manifest.signature_algorithm;
    manifest_record[RECOVERY_KEY_ID_OFFSET] = active_manifest.signing_key_id;
    RecoveryImageStorage_WriteU32(
        &manifest_record[RECOVERY_VERSION_OFFSET],
        active_manifest.firmware_version
    );
    RecoveryImageStorage_WriteU32(
        &manifest_record[RECOVERY_TARGET_OFFSET],
        active_manifest.target_id
    );
    RecoveryImageStorage_WriteU32(
        &manifest_record[RECOVERY_IMAGE_LENGTH_OFFSET],
        active_manifest.image_length
    );
    RecoveryImageStorage_WriteU32(
        &manifest_record[RECOVERY_IMAGE_CRC_OFFSET],
        active_manifest.image_crc32
    );
    memcpy(&manifest_record[RECOVERY_IMAGE_SHA_OFFSET],
           active_manifest.image_sha256,
           STAGED_IMAGE_SHA256_LENGTH);
    memcpy(&manifest_record[RECOVERY_SIGNATURE_OFFSET],
           active_manifest.signature,
           STAGED_IMAGE_SIGNATURE_LENGTH);
    RecoveryImageStorage_WriteU32(
        &manifest_record[RECOVERY_MANIFEST_CRC_OFFSET],
        RecoveryImageStorage_CalculateCrc32(
            manifest_record,
            RECOVERY_CRC_INPUT_LENGTH)
    );
    memcpy(&manifest_record[RECOVERY_COMMIT_OFFSET],
           recovery_commit,
           sizeof(recovery_commit));
}

static RecoveryDecodeResult RecoveryImageStorage_DecodeManifest(
    const uint8_t *record,
    StagedImageManifest *manifest,
    uint32_t *generation
)
{
    if (RecoveryImageStorage_IsUniform(
            record,
            RECOVERY_IMAGE_MANIFEST_SIZE_BYTES,
            0xFFU))
    {
        return RECOVERY_DECODE_EMPTY;
    }
    if (memcmp(&record[RECOVERY_COMMIT_OFFSET],
               recovery_commit,
               sizeof(recovery_commit)) != 0)
    {
        return RECOVERY_DECODE_UNCOMMITTED;
    }
    if ((memcmp(record, recovery_magic, sizeof(recovery_magic)) != 0) ||
        (RecoveryImageStorage_ReadU16(&record[4]) !=
         RECOVERY_FORMAT_VERSION) ||
        (RecoveryImageStorage_ReadU16(&record[6]) !=
         RECOVERY_IMAGE_MANIFEST_SIZE_BYTES) ||
        !RecoveryImageStorage_IsUniform(
            &record[RECOVERY_RESERVED_SHORT_OFFSET],
            2U,
            0U) ||
        !RecoveryImageStorage_IsUniform(
            &record[RECOVERY_RESERVED_LONG_OFFSET],
            RECOVERY_RESERVED_LONG_LENGTH,
            0U))
    {
        return RECOVERY_DECODE_FORMAT_ERROR;
    }
    if (RecoveryImageStorage_ReadU32(
            &record[RECOVERY_MANIFEST_CRC_OFFSET]) !=
        RecoveryImageStorage_CalculateCrc32(
            record,
            RECOVERY_CRC_INPUT_LENGTH))
    {
        return RECOVERY_DECODE_CRC_ERROR;
    }

    StagedImageManifest decoded;
    memset(&decoded, 0, sizeof(decoded));
    decoded.signature_algorithm = record[RECOVERY_ALGORITHM_OFFSET];
    decoded.signing_key_id = record[RECOVERY_KEY_ID_OFFSET];
    decoded.firmware_version = RecoveryImageStorage_ReadU32(
        &record[RECOVERY_VERSION_OFFSET]
    );
    decoded.target_id = RecoveryImageStorage_ReadU32(
        &record[RECOVERY_TARGET_OFFSET]
    );
    decoded.image_length = RecoveryImageStorage_ReadU32(
        &record[RECOVERY_IMAGE_LENGTH_OFFSET]
    );
    decoded.image_crc32 = RecoveryImageStorage_ReadU32(
        &record[RECOVERY_IMAGE_CRC_OFFSET]
    );
    memcpy(decoded.image_sha256,
           &record[RECOVERY_IMAGE_SHA_OFFSET],
           STAGED_IMAGE_SHA256_LENGTH);
    memcpy(decoded.signature,
           &record[RECOVERY_SIGNATURE_OFFSET],
           STAGED_IMAGE_SIGNATURE_LENGTH);

    if (!RecoveryImageStorage_ManifestIsValid(&decoded))
    {
        return RECOVERY_DECODE_SEMANTIC_ERROR;
    }

    *manifest = decoded;
    *generation = RecoveryImageStorage_ReadU32(
        &record[RECOVERY_GENERATION_OFFSET]
    );
    return RECOVERY_DECODE_VALID;
}

static void RecoveryImageStorage_Fail(RecoveryImageStorageResult result)
{
    if (result == RECOVERY_IMAGE_RESULT_MEDIA_FAILURE)
    {
        RecoveryImageStorage_Increment(&recovery_snapshot.media_failures);
    }
    recovery_snapshot.low_level_operation_pending = false;
    recovery_snapshot.state = RECOVERY_IMAGE_STATE_FAILED;
    recovery_snapshot.last_result = result;
    active_source_read = NULL;
    active_source_context = NULL;
    memset(&recovery_sha256, 0, sizeof(recovery_sha256));
    memset(copy_buffer, 0, sizeof(copy_buffer));
}

bool RecoveryImageStorage_Init(void)
{
    const uint32_t prior_attempts = recovery_snapshot.initialization_attempts;
    NorFlashDeviceSnapshot nor_snapshot;

    memset(&recovery_snapshot, 0, sizeof(recovery_snapshot));
    memset(&committed_manifest, 0, sizeof(committed_manifest));
    memset(&active_manifest, 0, sizeof(active_manifest));
    memset(manifest_record, 0, sizeof(manifest_record));
    memset(copy_buffer, 0, sizeof(copy_buffer));
    memset(verification_buffer, 0, sizeof(verification_buffer));
    memset(&recovery_sha256, 0, sizeof(recovery_sha256));
    active_source_read = NULL;
    active_source_context = NULL;
    recovery_snapshot.initialized = true;
    recovery_snapshot.state = RECOVERY_IMAGE_STATE_DISABLED;
    recovery_snapshot.initialization_attempts = prior_attempts;
    RecoveryImageStorage_Increment(&recovery_snapshot.initialization_attempts);

    if (!NorFlashDevice_GetSnapshot(&nor_snapshot) || !nor_snapshot.ready)
    {
        recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_NOT_READY;
        return false;
    }

    RecoveryImageStorage_Increment(&recovery_snapshot.manifest_reads);
    if (!NorFlashDevice_Read(
            RECOVERY_IMAGE_SLOT_BASE_ADDRESS,
            manifest_record,
            RECOVERY_IMAGE_MANIFEST_SIZE_BYTES))
    {
        RecoveryImageStorage_Increment(&recovery_snapshot.media_failures);
        recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_MEDIA_FAILURE;
        return false;
    }

    uint32_t generation = 0U;
    const RecoveryDecodeResult decoded = RecoveryImageStorage_DecodeManifest(
        manifest_record,
        &committed_manifest,
        &generation
    );
    recovery_snapshot.ready = true;
    recovery_snapshot.state = RECOVERY_IMAGE_STATE_IDLE;

    switch (decoded)
    {
        case RECOVERY_DECODE_EMPTY:
            RecoveryImageStorage_Increment(&recovery_snapshot.empty_manifests);
            recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_READY_EMPTY;
            return true;
        case RECOVERY_DECODE_VALID:
            recovery_snapshot.manifest_valid = true;
            recovery_snapshot.generation = generation;
            recovery_snapshot.image_length = committed_manifest.image_length;
            recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_READY_VALID;
            return true;
        case RECOVERY_DECODE_UNCOMMITTED:
            RecoveryImageStorage_Increment(
                &recovery_snapshot.uncommitted_manifests
            );
            recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_UNCOMMITTED;
            return true;
        case RECOVERY_DECODE_FORMAT_ERROR:
            RecoveryImageStorage_Increment(&recovery_snapshot.format_failures);
            recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_FORMAT_ERROR;
            return true;
        case RECOVERY_DECODE_CRC_ERROR:
            RecoveryImageStorage_Increment(&recovery_snapshot.crc_failures);
            recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_CRC_ERROR;
            return true;
        case RECOVERY_DECODE_SEMANTIC_ERROR:
        default:
            RecoveryImageStorage_Increment(
                &recovery_snapshot.semantic_failures
            );
            recovery_snapshot.last_result =
                RECOVERY_IMAGE_RESULT_SEMANTIC_ERROR;
            return true;
    }
}

bool RecoveryImageStorage_StartCreate(
    const StagedImageManifest *manifest,
    uint32_t generation,
    RecoveryImageSourceReadCallback source_read,
    void *source_context,
    uint32_t now_ms
)
{
    RecoveryImageStorage_Increment(&recovery_snapshot.creation_requests);

    if ((recovery_snapshot.state != RECOVERY_IMAGE_STATE_IDLE) &&
        (recovery_snapshot.state != RECOVERY_IMAGE_STATE_COMPLETE) &&
        (recovery_snapshot.state != RECOVERY_IMAGE_STATE_FAILED))
    {
        RecoveryImageStorage_Increment(&recovery_snapshot.busy_rejections);
        recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_BUSY;
        return false;
    }
    if (!recovery_snapshot.ready)
    {
        recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_NOT_READY;
        return false;
    }
    if (!RecoveryImageStorage_ManifestIsValid(manifest) ||
        (source_read == NULL))
    {
        RecoveryImageStorage_Increment(&recovery_snapshot.invalid_requests);
        recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_INVALID_ARGUMENT;
        return false;
    }

    active_manifest = *manifest;
    active_source_read = source_read;
    active_source_context = source_context;
    recovery_snapshot.manifest_valid = false;
    recovery_snapshot.generation = generation;
    recovery_snapshot.image_length = manifest->image_length;
    recovery_snapshot.copied_length = 0U;
    recovery_snapshot.next_erase_address = RECOVERY_IMAGE_SLOT_BASE_ADDRESS;
    recovery_snapshot.erase_end_address =
        RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
        RECOVERY_IMAGE_DATA_OFFSET_BYTES +
        ((manifest->image_length + NOR_FLASH_DEVICE_SECTOR_SIZE - 1U) &
         ~(NOR_FLASH_DEVICE_SECTOR_SIZE - 1U));
    recovery_snapshot.low_level_operation_pending = false;
    recovery_snapshot.state = RECOVERY_IMAGE_STATE_ERASING_MANIFEST;
    recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_IN_PROGRESS;
    recovery_crc = RECOVERY_CRC_INITIAL;
    pending_copy_length = 0U;
    memset(&committed_manifest, 0, sizeof(committed_manifest));
    memset(manifest_record, 0, sizeof(manifest_record));
    memset(copy_buffer, 0, sizeof(copy_buffer));
    memset(verification_buffer, 0, sizeof(verification_buffer));
    if (!Sha256_Init(&recovery_sha256))
    {
        recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_INTERNAL_ERROR;
        recovery_snapshot.state = RECOVERY_IMAGE_STATE_FAILED;
        return false;
    }

    (void)now_ms;
    RecoveryImageStorage_Increment(&recovery_snapshot.accepted_creations);
    return true;
}

static bool RecoveryImageStorage_LowLevelSucceeded(void)
{
    NorFlashDeviceSnapshot snapshot;
    return NorFlashDevice_GetSnapshot(&snapshot) && snapshot.ready &&
           (snapshot.last_result == NOR_FLASH_RESULT_SUCCESS);
}

static bool RecoveryImageStorage_AdvancePending(uint32_t now_ms)
{
    if (!recovery_snapshot.low_level_operation_pending)
    {
        return false;
    }

    NorFlashDevice_Process(now_ms);
    if (NorFlashDevice_IsBusy())
    {
        return true;
    }

    recovery_snapshot.low_level_operation_pending = false;
    if (!RecoveryImageStorage_LowLevelSucceeded())
    {
        RecoveryImageStorage_Fail(RECOVERY_IMAGE_RESULT_MEDIA_FAILURE);
        return true;
    }

    switch (recovery_snapshot.state)
    {
        case RECOVERY_IMAGE_STATE_ERASING_MANIFEST:
            RecoveryImageStorage_Increment(&recovery_snapshot.sectors_erased);
            recovery_snapshot.next_erase_address =
                RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
                RECOVERY_IMAGE_DATA_OFFSET_BYTES;
            recovery_snapshot.state = RECOVERY_IMAGE_STATE_ERASING_IMAGE;
            break;
        case RECOVERY_IMAGE_STATE_ERASING_IMAGE:
            RecoveryImageStorage_Increment(&recovery_snapshot.sectors_erased);
            recovery_snapshot.next_erase_address +=
                NOR_FLASH_DEVICE_SECTOR_SIZE;
            if (recovery_snapshot.next_erase_address >=
                recovery_snapshot.erase_end_address)
            {
                recovery_snapshot.state = RECOVERY_IMAGE_STATE_COPYING_IMAGE;
            }
            break;
        case RECOVERY_IMAGE_STATE_COPYING_IMAGE:
            recovery_snapshot.copied_length += pending_copy_length;
            RecoveryImageStorage_Add(
                &recovery_snapshot.bytes_copied,
                pending_copy_length
            );
            RecoveryImageStorage_Increment(&recovery_snapshot.pages_programmed);
            pending_copy_length = 0U;
            break;
        case RECOVERY_IMAGE_STATE_WRITING_BODY:
            recovery_snapshot.state = RECOVERY_IMAGE_STATE_VERIFYING_BODY;
            break;
        case RECOVERY_IMAGE_STATE_WRITING_COMMIT:
            recovery_snapshot.state = RECOVERY_IMAGE_STATE_VERIFYING_COMMIT;
            break;
        default:
            RecoveryImageStorage_Fail(RECOVERY_IMAGE_RESULT_INTERNAL_ERROR);
            break;
    }
    return true;
}

static void RecoveryImageStorage_StartErase(uint32_t address, uint32_t now_ms)
{
    RecoveryImageStorage_Increment(&recovery_snapshot.sector_erase_requests);
    if (!NorFlashDevice_StartSectorErase(address, now_ms))
    {
        RecoveryImageStorage_Fail(RECOVERY_IMAGE_RESULT_MEDIA_FAILURE);
        return;
    }
    recovery_snapshot.low_level_operation_pending = true;
}

static void RecoveryImageStorage_ProcessCopy(uint32_t now_ms)
{
    if (recovery_snapshot.copied_length == recovery_snapshot.image_length)
    {
        uint8_t digest[STAGED_IMAGE_SHA256_LENGTH];
        const uint32_t computed_crc = recovery_crc ^ RECOVERY_CRC_INITIAL;
        if (!Sha256_Final(&recovery_sha256, digest))
        {
            RecoveryImageStorage_Fail(RECOVERY_IMAGE_RESULT_INTERNAL_ERROR);
            return;
        }
        if (computed_crc != active_manifest.image_crc32)
        {
            RecoveryImageStorage_Increment(&recovery_snapshot.source_failures);
            memset(digest, 0, sizeof(digest));
            RecoveryImageStorage_Fail(
                RECOVERY_IMAGE_RESULT_SOURCE_CRC_MISMATCH
            );
            return;
        }
        if (memcmp(digest,
                   active_manifest.image_sha256,
                   sizeof(digest)) != 0)
        {
            RecoveryImageStorage_Increment(&recovery_snapshot.source_failures);
            memset(digest, 0, sizeof(digest));
            RecoveryImageStorage_Fail(
                RECOVERY_IMAGE_RESULT_SOURCE_SHA_MISMATCH
            );
            return;
        }
        memset(digest, 0, sizeof(digest));
        RecoveryImageStorage_EncodeManifest();
        recovery_snapshot.state = RECOVERY_IMAGE_STATE_WRITING_BODY;
        return;
    }

    const uint32_t remaining =
        recovery_snapshot.image_length - recovery_snapshot.copied_length;
    const size_t length = (remaining > NOR_FLASH_DEVICE_PAGE_SIZE) ?
        NOR_FLASH_DEVICE_PAGE_SIZE : (size_t)remaining;

    RecoveryImageStorage_Increment(&recovery_snapshot.source_read_attempts);
    if (!active_source_read(
            recovery_snapshot.copied_length,
            copy_buffer,
            length,
            active_source_context))
    {
        RecoveryImageStorage_Increment(&recovery_snapshot.source_failures);
        RecoveryImageStorage_Fail(RECOVERY_IMAGE_RESULT_SOURCE_FAILURE);
        return;
    }
    RecoveryImageStorage_Increment(&recovery_snapshot.successful_source_reads);
    if (!Sha256_Update(&recovery_sha256, copy_buffer, length))
    {
        RecoveryImageStorage_Fail(RECOVERY_IMAGE_RESULT_INTERNAL_ERROR);
        return;
    }
    recovery_crc = RecoveryImageStorage_UpdateCrc32(
        recovery_crc,
        copy_buffer,
        length
    );

    RecoveryImageStorage_Increment(&recovery_snapshot.page_program_requests);
    if (!NorFlashDevice_StartPageProgram(
            RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
            RECOVERY_IMAGE_DATA_OFFSET_BYTES +
            recovery_snapshot.copied_length,
            copy_buffer,
            length,
            now_ms))
    {
        RecoveryImageStorage_Fail(RECOVERY_IMAGE_RESULT_MEDIA_FAILURE);
        return;
    }
    pending_copy_length = (uint32_t)length;
    recovery_snapshot.low_level_operation_pending = true;
}

void RecoveryImageStorage_Process(uint32_t now_ms)
{
    if (RecoveryImageStorage_AdvancePending(now_ms))
    {
        return;
    }

    switch (recovery_snapshot.state)
    {
        case RECOVERY_IMAGE_STATE_ERASING_MANIFEST:
            RecoveryImageStorage_StartErase(
                RECOVERY_IMAGE_SLOT_BASE_ADDRESS,
                now_ms
            );
            break;
        case RECOVERY_IMAGE_STATE_ERASING_IMAGE:
            if (recovery_snapshot.next_erase_address <
                recovery_snapshot.erase_end_address)
            {
                RecoveryImageStorage_StartErase(
                    recovery_snapshot.next_erase_address,
                    now_ms
                );
            }
            else
            {
                recovery_snapshot.state = RECOVERY_IMAGE_STATE_COPYING_IMAGE;
            }
            break;
        case RECOVERY_IMAGE_STATE_COPYING_IMAGE:
            RecoveryImageStorage_ProcessCopy(now_ms);
            break;
        case RECOVERY_IMAGE_STATE_WRITING_BODY:
            RecoveryImageStorage_Increment(
                &recovery_snapshot.page_program_requests
            );
            if (!NorFlashDevice_StartPageProgram(
                    RECOVERY_IMAGE_SLOT_BASE_ADDRESS,
                    manifest_record,
                    RECOVERY_MANIFEST_BODY_LENGTH,
                    now_ms))
            {
                RecoveryImageStorage_Fail(
                    RECOVERY_IMAGE_RESULT_MEDIA_FAILURE
                );
            }
            else
            {
                recovery_snapshot.low_level_operation_pending = true;
            }
            break;
        case RECOVERY_IMAGE_STATE_VERIFYING_BODY:
            if (!NorFlashDevice_Read(
                    RECOVERY_IMAGE_SLOT_BASE_ADDRESS,
                    verification_buffer,
                    RECOVERY_MANIFEST_BODY_LENGTH))
            {
                RecoveryImageStorage_Fail(
                    RECOVERY_IMAGE_RESULT_MEDIA_FAILURE
                );
            }
            else if (memcmp(verification_buffer,
                            manifest_record,
                            RECOVERY_MANIFEST_BODY_LENGTH) != 0)
            {
                RecoveryImageStorage_Increment(
                    &recovery_snapshot.verification_failures
                );
                RecoveryImageStorage_Fail(
                    RECOVERY_IMAGE_RESULT_VERIFICATION_FAILED
                );
            }
            else
            {
                recovery_snapshot.state =
                    RECOVERY_IMAGE_STATE_WRITING_COMMIT;
            }
            break;
        case RECOVERY_IMAGE_STATE_WRITING_COMMIT:
            RecoveryImageStorage_Increment(
                &recovery_snapshot.page_program_requests
            );
            if (!NorFlashDevice_StartPageProgram(
                    RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
                    RECOVERY_COMMIT_OFFSET,
                    recovery_commit,
                    sizeof(recovery_commit),
                    now_ms))
            {
                RecoveryImageStorage_Fail(
                    RECOVERY_IMAGE_RESULT_MEDIA_FAILURE
                );
            }
            else
            {
                recovery_snapshot.low_level_operation_pending = true;
            }
            break;
        case RECOVERY_IMAGE_STATE_VERIFYING_COMMIT:
            if (!NorFlashDevice_Read(
                    RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
                    RECOVERY_COMMIT_OFFSET,
                    verification_buffer,
                    sizeof(recovery_commit)))
            {
                RecoveryImageStorage_Fail(
                    RECOVERY_IMAGE_RESULT_MEDIA_FAILURE
                );
            }
            else if (memcmp(verification_buffer,
                            recovery_commit,
                            sizeof(recovery_commit)) != 0)
            {
                RecoveryImageStorage_Increment(
                    &recovery_snapshot.verification_failures
                );
                RecoveryImageStorage_Fail(
                    RECOVERY_IMAGE_RESULT_VERIFICATION_FAILED
                );
            }
            else
            {
                committed_manifest = active_manifest;
                recovery_snapshot.manifest_valid = true;
                recovery_snapshot.state = RECOVERY_IMAGE_STATE_COMPLETE;
                recovery_snapshot.last_result = RECOVERY_IMAGE_RESULT_SUCCESS;
                RecoveryImageStorage_Increment(
                    &recovery_snapshot.successful_creations
                );
                active_source_read = NULL;
                active_source_context = NULL;
                memset(copy_buffer, 0, sizeof(copy_buffer));
                memset(&recovery_sha256, 0, sizeof(recovery_sha256));
            }
            break;
        default:
            break;
    }
}

bool RecoveryImageStorage_Read(
    uint32_t offset,
    uint8_t *data,
    size_t length
)
{
    if (!recovery_snapshot.ready || !recovery_snapshot.manifest_valid ||
        recovery_snapshot.low_level_operation_pending ||
        ((recovery_snapshot.state != RECOVERY_IMAGE_STATE_IDLE) &&
         (recovery_snapshot.state != RECOVERY_IMAGE_STATE_COMPLETE)) ||
        (data == NULL) || (length == 0U) ||
        (length > NOR_FLASH_DEVICE_PAGE_SIZE) ||
        (offset >= committed_manifest.image_length) ||
        (length > (size_t)(committed_manifest.image_length - offset)))
    {
        return false;
    }

    RecoveryImageStorage_Increment(&recovery_snapshot.recovery_reads);
    if (!NorFlashDevice_Read(
            RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
            RECOVERY_IMAGE_DATA_OFFSET_BYTES + offset,
            data,
            length))
    {
        RecoveryImageStorage_Increment(&recovery_snapshot.media_failures);
        return false;
    }
    RecoveryImageStorage_Add(
        &recovery_snapshot.recovery_bytes_read,
        length
    );
    return true;
}

bool RecoveryImageStorage_GetManifest(
    StagedImageManifest *manifest,
    uint32_t *generation
)
{
    if ((manifest == NULL) || (generation == NULL) ||
        !recovery_snapshot.ready || !recovery_snapshot.manifest_valid ||
        recovery_snapshot.low_level_operation_pending ||
        ((recovery_snapshot.state != RECOVERY_IMAGE_STATE_IDLE) &&
         (recovery_snapshot.state != RECOVERY_IMAGE_STATE_COMPLETE)))
    {
        return false;
    }
    *manifest = committed_manifest;
    *generation = recovery_snapshot.generation;
    return true;
}

bool RecoveryImageStorage_GetSnapshot(
    RecoveryImageStorageSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = recovery_snapshot;
    return true;
}

const char *RecoveryImageStorage_StateToString(
    RecoveryImageStorageState state
)
{
    switch (state)
    {
        case RECOVERY_IMAGE_STATE_DISABLED:
            return "DISABLED";
        case RECOVERY_IMAGE_STATE_IDLE:
            return "IDLE";
        case RECOVERY_IMAGE_STATE_ERASING_MANIFEST:
            return "ERASING_MANIFEST";
        case RECOVERY_IMAGE_STATE_ERASING_IMAGE:
            return "ERASING_IMAGE";
        case RECOVERY_IMAGE_STATE_COPYING_IMAGE:
            return "COPYING_IMAGE";
        case RECOVERY_IMAGE_STATE_WRITING_BODY:
            return "WRITING_BODY";
        case RECOVERY_IMAGE_STATE_VERIFYING_BODY:
            return "VERIFYING_BODY";
        case RECOVERY_IMAGE_STATE_WRITING_COMMIT:
            return "WRITING_COMMIT";
        case RECOVERY_IMAGE_STATE_VERIFYING_COMMIT:
            return "VERIFYING_COMMIT";
        case RECOVERY_IMAGE_STATE_COMPLETE:
            return "COMPLETE";
        case RECOVERY_IMAGE_STATE_FAILED:
            return "FAILED";
        default:
            return "UNKNOWN";
    }
}

const char *RecoveryImageStorage_ResultToString(
    RecoveryImageStorageResult result
)
{
    switch (result)
    {
        case RECOVERY_IMAGE_RESULT_NONE:
            return "NONE";
        case RECOVERY_IMAGE_RESULT_READY_EMPTY:
            return "READY_EMPTY";
        case RECOVERY_IMAGE_RESULT_READY_VALID:
            return "READY_VALID";
        case RECOVERY_IMAGE_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";
        case RECOVERY_IMAGE_RESULT_SUCCESS:
            return "SUCCESS";
        case RECOVERY_IMAGE_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";
        case RECOVERY_IMAGE_RESULT_NOT_READY:
            return "NOT_READY";
        case RECOVERY_IMAGE_RESULT_BUSY:
            return "BUSY";
        case RECOVERY_IMAGE_RESULT_UNCOMMITTED:
            return "UNCOMMITTED";
        case RECOVERY_IMAGE_RESULT_FORMAT_ERROR:
            return "FORMAT_ERROR";
        case RECOVERY_IMAGE_RESULT_CRC_ERROR:
            return "CRC_ERROR";
        case RECOVERY_IMAGE_RESULT_SEMANTIC_ERROR:
            return "SEMANTIC_ERROR";
        case RECOVERY_IMAGE_RESULT_SOURCE_FAILURE:
            return "SOURCE_FAILURE";
        case RECOVERY_IMAGE_RESULT_SOURCE_CRC_MISMATCH:
            return "SOURCE_CRC_MISMATCH";
        case RECOVERY_IMAGE_RESULT_SOURCE_SHA_MISMATCH:
            return "SOURCE_SHA_MISMATCH";
        case RECOVERY_IMAGE_RESULT_MEDIA_FAILURE:
            return "MEDIA_FAILURE";
        case RECOVERY_IMAGE_RESULT_VERIFICATION_FAILED:
            return "VERIFICATION_FAILED";
        case RECOVERY_IMAGE_RESULT_INTERNAL_ERROR:
            return "INTERNAL_ERROR";
        default:
            return "UNKNOWN";
    }
}
