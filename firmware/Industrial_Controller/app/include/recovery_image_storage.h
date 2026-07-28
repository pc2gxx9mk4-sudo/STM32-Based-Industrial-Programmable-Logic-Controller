/**
 * @file recovery_image_storage.h
 * @brief Owns the commit-last confirmed-image slot in external NOR.
 */

#ifndef RECOVERY_IMAGE_STORAGE_H
#define RECOVERY_IMAGE_STORAGE_H

#include "staged_image_storage.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief First byte owned by confirmed recovery storage. */
#define RECOVERY_IMAGE_SLOT_BASE_ADDRESS 0x00100000UL

/** @brief Exact reserved recovery slot length. */
#define RECOVERY_IMAGE_SLOT_SIZE_BYTES 0x00080000UL

/** @brief Exact serialized recovery manifest length. */
#define RECOVERY_IMAGE_MANIFEST_SIZE_BYTES 256U

/** @brief Offset from recovery slot base to image byte zero. */
#define RECOVERY_IMAGE_DATA_OFFSET_BYTES 4096U

/** @brief Maximum recovery image length, equal to application capacity. */
#define RECOVERY_IMAGE_MAX_LENGTH_BYTES 0x00070000UL

/** @brief Reads confirmed internal source bytes at a zero-based offset. */
typedef bool (*RecoveryImageSourceReadCallback)(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
);

/** @brief Cooperative recovery creation state. */
typedef enum
{
    RECOVERY_IMAGE_STATE_DISABLED = 0,
    RECOVERY_IMAGE_STATE_IDLE,
    RECOVERY_IMAGE_STATE_ERASING_MANIFEST,
    RECOVERY_IMAGE_STATE_ERASING_IMAGE,
    RECOVERY_IMAGE_STATE_COPYING_IMAGE,
    RECOVERY_IMAGE_STATE_WRITING_BODY,
    RECOVERY_IMAGE_STATE_VERIFYING_BODY,
    RECOVERY_IMAGE_STATE_WRITING_COMMIT,
    RECOVERY_IMAGE_STATE_VERIFYING_COMMIT,
    RECOVERY_IMAGE_STATE_COMPLETE,
    RECOVERY_IMAGE_STATE_FAILED
} RecoveryImageStorageState;

/** @brief Stable recovery-storage result. */
typedef enum
{
    RECOVERY_IMAGE_RESULT_NONE = 0,
    RECOVERY_IMAGE_RESULT_READY_EMPTY,
    RECOVERY_IMAGE_RESULT_READY_VALID,
    RECOVERY_IMAGE_RESULT_IN_PROGRESS,
    RECOVERY_IMAGE_RESULT_SUCCESS,
    RECOVERY_IMAGE_RESULT_INVALID_ARGUMENT,
    RECOVERY_IMAGE_RESULT_NOT_READY,
    RECOVERY_IMAGE_RESULT_BUSY,
    RECOVERY_IMAGE_RESULT_UNCOMMITTED,
    RECOVERY_IMAGE_RESULT_FORMAT_ERROR,
    RECOVERY_IMAGE_RESULT_CRC_ERROR,
    RECOVERY_IMAGE_RESULT_SEMANTIC_ERROR,
    RECOVERY_IMAGE_RESULT_SOURCE_FAILURE,
    RECOVERY_IMAGE_RESULT_SOURCE_CRC_MISMATCH,
    RECOVERY_IMAGE_RESULT_SOURCE_SHA_MISMATCH,
    RECOVERY_IMAGE_RESULT_MEDIA_FAILURE,
    RECOVERY_IMAGE_RESULT_VERIFICATION_FAILED,
    RECOVERY_IMAGE_RESULT_INTERNAL_ERROR
} RecoveryImageStorageResult;

/** @brief Cached recovery manifest and operation diagnostics. */
typedef struct
{
    bool initialized;
    bool ready;
    bool manifest_valid;
    bool low_level_operation_pending;
    RecoveryImageStorageState state;
    RecoveryImageStorageResult last_result;
    uint32_t generation;
    uint32_t image_length;
    uint32_t copied_length;
    uint32_t next_erase_address;
    uint32_t erase_end_address;
    uint32_t initialization_attempts;
    uint32_t creation_requests;
    uint32_t accepted_creations;
    uint32_t source_read_attempts;
    uint32_t successful_source_reads;
    uint32_t bytes_copied;
    uint32_t sector_erase_requests;
    uint32_t sectors_erased;
    uint32_t page_program_requests;
    uint32_t pages_programmed;
    uint32_t manifest_reads;
    uint32_t recovery_reads;
    uint32_t recovery_bytes_read;
    uint32_t empty_manifests;
    uint32_t uncommitted_manifests;
    uint32_t format_failures;
    uint32_t crc_failures;
    uint32_t semantic_failures;
    uint32_t source_failures;
    uint32_t media_failures;
    uint32_t verification_failures;
    uint32_t busy_rejections;
    uint32_t invalid_requests;
    uint32_t successful_creations;
} RecoveryImageStorageSnapshot;

/** @brief Performs a read-only recovery-manifest scan. */
bool RecoveryImageStorage_Init(void);

/** @brief Starts replacement from an already authenticated source image. */
bool RecoveryImageStorage_StartCreate(
    const StagedImageManifest *manifest,
    uint32_t generation,
    RecoveryImageSourceReadCallback source_read,
    void *source_context,
    uint32_t now_ms
);

/** @brief Advances at most one lower-level NOR transaction. */
void RecoveryImageStorage_Process(uint32_t now_ms);

/** @brief Reads exact committed recovery image bytes. */
bool RecoveryImageStorage_Read(
    uint32_t offset,
    uint8_t *data,
    size_t length
);

/** @brief Copies the committed signed manifest and generation. */
bool RecoveryImageStorage_GetManifest(
    StagedImageManifest *manifest,
    uint32_t *generation
);

/** @brief Copies cached diagnostics without media access. */
bool RecoveryImageStorage_GetSnapshot(
    RecoveryImageStorageSnapshot *snapshot
);

/** @brief Converts state to a stable English string. */
const char *RecoveryImageStorage_StateToString(
    RecoveryImageStorageState state
);

/** @brief Converts result to a stable English string. */
const char *RecoveryImageStorage_ResultToString(
    RecoveryImageStorageResult result
);

_Static_assert(
    RECOVERY_IMAGE_SLOT_BASE_ADDRESS +
    RECOVERY_IMAGE_SLOT_SIZE_BYTES == 0x00180000UL,
    "Recovery slot allocation changed"
);
_Static_assert(
    RECOVERY_IMAGE_DATA_OFFSET_BYTES +
    RECOVERY_IMAGE_MAX_LENGTH_BYTES <= RECOVERY_IMAGE_SLOT_SIZE_BYTES,
    "Recovery image exceeds its slot"
);

#endif /* RECOVERY_IMAGE_STORAGE_H */
