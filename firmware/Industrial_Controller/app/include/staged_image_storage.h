/**
 * @file staged_image_storage.h
 * @brief Defines power-loss-tolerant external-NOR image staging.
 */

#ifndef STAGED_IMAGE_STORAGE_H
#define STAGED_IMAGE_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Number of independent external-NOR staging slots. */
#define STAGED_IMAGE_SLOT_COUNT 2U

/** @brief Size of one complete manifest-plus-image slot. */
#define STAGED_IMAGE_SLOT_SIZE_BYTES 0x00080000UL

/** @brief Size of the serialized manifest record. */
#define STAGED_IMAGE_MANIFEST_SIZE_BYTES 256U

/** @brief Offset from slot base to the first image byte. */
#define STAGED_IMAGE_DATA_OFFSET_BYTES 4096U

/** @brief Maximum image length accepted by one slot. */
#define STAGED_IMAGE_MAX_LENGTH_BYTES \
    (STAGED_IMAGE_SLOT_SIZE_BYTES - STAGED_IMAGE_DATA_OFFSET_BYTES)

/** @brief Declared SHA-256 digest length. */
#define STAGED_IMAGE_SHA256_LENGTH 32U

/** @brief Opaque fixed-width signature field length. */
#define STAGED_IMAGE_SIGNATURE_LENGTH 64U

/** @brief Slot identifier. */
typedef enum
{
    STAGED_IMAGE_SLOT_A = 0,
    STAGED_IMAGE_SLOT_B = 1,
    STAGED_IMAGE_SLOT_NONE = 0xFF
} StagedImageSlot;

/** @brief High-level cooperative staging phase. */
typedef enum
{
    STAGED_IMAGE_PHASE_IDLE = 0,
    STAGED_IMAGE_PHASE_PREPARE_ERASE,
    STAGED_IMAGE_PHASE_READY_FOR_DATA,
    STAGED_IMAGE_PHASE_WRITE_DATA,
    STAGED_IMAGE_PHASE_FINALIZE_BODY,
    STAGED_IMAGE_PHASE_FINALIZE_COMMIT,
    STAGED_IMAGE_PHASE_FAILED
} StagedImagePhase;

/** @brief Result retained for the latest staging request or operation. */
typedef enum
{
    STAGED_IMAGE_RESULT_NONE = 0,
    STAGED_IMAGE_RESULT_IN_PROGRESS,
    STAGED_IMAGE_RESULT_SUCCESS,
    STAGED_IMAGE_RESULT_INVALID_ARGUMENT,
    STAGED_IMAGE_RESULT_NOT_READY,
    STAGED_IMAGE_RESULT_BUSY,
    STAGED_IMAGE_RESULT_PRESERVE_NEWEST,
    STAGED_IMAGE_RESULT_OUT_OF_ORDER,
    STAGED_IMAGE_RESULT_CRC_MISMATCH,
    STAGED_IMAGE_RESULT_ABORTED,
    STAGED_IMAGE_RESULT_MEDIA_FAILURE,
    STAGED_IMAGE_RESULT_RECOVERY_CONFLICT
} StagedImageResult;

/** @brief Caller-provided manifest fields stored with a staged image. */
typedef struct
{
    uint8_t signature_algorithm;
    uint8_t signing_key_id;
    uint32_t firmware_version;
    uint32_t target_id;
    uint32_t image_length;
    uint32_t image_crc32;
    uint8_t image_sha256[STAGED_IMAGE_SHA256_LENGTH];
    uint8_t signature[STAGED_IMAGE_SIGNATURE_LENGTH];
} StagedImageManifest;

/** @brief Cached manifest state for one slot. */
typedef struct
{
    bool manifest_valid;
    uint32_t generation;
    StagedImageManifest manifest;
} StagedImageSlotInfo;

/** @brief Cached read-only staging diagnostic snapshot. */
typedef struct
{
    bool initialized;
    bool ready;
    bool recovery_conflict;
    bool abort_requested;
    bool low_level_operation_pending;
    bool read_lease_active;
    StagedImagePhase phase;
    StagedImageResult last_result;
    StagedImageSlot target_slot;
    StagedImageSlot newest_slot;
    StagedImageSlot read_lease_slot;
    uint32_t newest_generation;
    uint32_t next_generation;
    uint32_t expected_length;
    uint32_t received_length;
    uint32_t running_crc32;
    uint32_t next_erase_address;
    uint32_t erase_end_address;
    uint32_t initialization_attempts;
    uint32_t empty_manifest_count;
    uint32_t valid_manifest_count;
    uint32_t uncommitted_manifest_count;
    uint32_t format_failures;
    uint32_t semantic_failures;
    uint32_t metadata_crc_failures;
    uint32_t recovery_io_failures;
    uint32_t prepare_requests;
    uint32_t successful_preparations;
    uint32_t write_requests;
    uint32_t successful_writes;
    uint32_t finalize_requests;
    uint32_t successful_finalizations;
    uint32_t bytes_written;
    uint32_t sectors_erased;
    uint32_t busy_rejections;
    uint32_t invalid_request_count;
    uint32_t preserve_newest_rejections;
    uint32_t out_of_order_rejections;
    uint32_t image_crc_failures;
    uint32_t media_failures;
    uint32_t abort_requests;
    uint32_t successful_aborts;
    uint32_t read_lease_requests;
    uint32_t successful_read_leases;
    uint32_t read_lease_rejections;
    uint32_t read_lease_releases;
} StagedImageStorageSnapshot;

/**
 * @brief Performs read-only recovery of both staged-image manifests.
 *
 * @return true when NOR is ready and generation recovery is unambiguous.
 */
bool StagedImageStorage_Init(void);

/**
 * @brief Begins cooperative erasure of an eligible target slot.
 *
 * @param slot Slot to invalidate and prepare.
 * @param manifest Candidate manifest supplied by a future update coordinator.
 * @param now_ms Current monotonic millisecond tick.
 * @return true when the request is accepted; otherwise false.
 */
bool StagedImageStorage_StartPrepare(
    StagedImageSlot slot,
    const StagedImageManifest *manifest,
    uint32_t now_ms
);

/**
 * @brief Enqueues the next sequential, page-bounded image chunk.
 *
 * @param offset Zero-based image offset; must equal committed progress.
 * @param data Source data copied before return.
 * @param length Number of bytes from 1 to 256.
 * @param now_ms Current monotonic millisecond tick.
 * @return true when the chunk is accepted; otherwise false.
 */
bool StagedImageStorage_StartWrite(
    uint32_t offset,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
);

/**
 * @brief Begins commit-last manifest finalization after full image reception.
 *
 * @param now_ms Current monotonic millisecond tick.
 * @return true when length and CRC checks pass; otherwise false.
 */
bool StagedImageStorage_StartFinalize(uint32_t now_ms);

/**
 * @brief Requests abandonment before the one-way commit operation begins.
 *
 * An already-active NOR operation is allowed to finish. No later media
 * operation is started and the target remains manifest-invalid.
 *
 * @return true when abort is accepted; otherwise false.
 */
bool StagedImageStorage_RequestAbort(void);

/** @brief Advances at most one lower-level NOR transaction. */
void StagedImageStorage_Process(uint32_t now_ms);

/** @brief Returns true while a staged operation requires scheduler service. */
bool StagedImageStorage_HasPendingWork(void);

/**
 * @brief Acquires exclusive read ownership of one committed image slot.
 *
 * While held, a new staged-image preparation cannot start.
 */
bool StagedImageStorage_AcquireReadLease(StagedImageSlot slot);

/** @brief Releases exclusive read ownership held for the selected slot. */
bool StagedImageStorage_ReleaseReadLease(StagedImageSlot slot);

/** @brief Reports whether the selected slot currently owns the read lease. */
bool StagedImageStorage_IsReadLeaseHeld(StagedImageSlot slot);

/**
 * @brief Returns the stable image address and length for a leased valid slot.
 */
bool StagedImageStorage_GetLeasedImageRange(
    StagedImageSlot slot,
    uint32_t *address,
    uint32_t *length
);

/**
 * @brief Copies cached information for one slot without media access.
 *
 * @param slot Slot identifier.
 * @param info Destination information.
 * @return true for a valid slot and non-null destination; otherwise false.
 */
bool StagedImageStorage_GetSlot(
    StagedImageSlot slot,
    StagedImageSlotInfo *info
);

/** @brief Copies cached storage diagnostics without media access. */
bool StagedImageStorage_GetSnapshot(
    StagedImageStorageSnapshot *snapshot
);

/** @brief Converts a slot identifier to a diagnostic string. */
const char *StagedImageStorage_SlotToString(StagedImageSlot slot);

/** @brief Converts a phase identifier to a diagnostic string. */
const char *StagedImageStorage_PhaseToString(StagedImagePhase phase);

/** @brief Converts a result identifier to a diagnostic string. */
const char *StagedImageStorage_ResultToString(StagedImageResult result);

#endif /* STAGED_IMAGE_STORAGE_H */
