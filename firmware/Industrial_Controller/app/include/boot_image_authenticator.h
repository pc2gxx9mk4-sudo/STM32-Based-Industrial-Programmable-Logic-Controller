/**
 * @file boot_image_authenticator.h
 * @brief Authenticates signed images from a caller-owned bounded reader.
 */

#ifndef BOOT_IMAGE_AUTHENTICATOR_H
#define BOOT_IMAGE_AUTHENTICATOR_H

#include "boot_image_identity.h"
#include "signed_image_verifier.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Maximum bytes requested from the source in one process step. */
#define BOOT_IMAGE_AUTHENTICATOR_CHUNK_SIZE 256U

/** @brief Reads exact image bytes at a zero-based source offset. */
typedef bool (*BootImageAuthenticatorReadCallback)(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
);

/** @brief Immutable reader binding copied for one authentication request. */
typedef struct
{
    BootImageAuthenticatorReadCallback read;
    void *context;
} BootImageAuthenticatorSource;

/** @brief Cooperative authentication state. */
typedef enum
{
    BOOT_IMAGE_AUTH_STATE_DISABLED = 0,
    BOOT_IMAGE_AUTH_STATE_IDLE,
    BOOT_IMAGE_AUTH_STATE_VERIFYING_SIGNATURE,
    BOOT_IMAGE_AUTH_STATE_HASHING,
    BOOT_IMAGE_AUTH_STATE_AUTHENTIC,
    BOOT_IMAGE_AUTH_STATE_REJECTED,
    BOOT_IMAGE_AUTH_STATE_FAILED
} BootImageAuthenticatorState;

/** @brief Stable authentication result. */
typedef enum
{
    BOOT_IMAGE_AUTH_RESULT_NONE = 0,
    BOOT_IMAGE_AUTH_RESULT_READY,
    BOOT_IMAGE_AUTH_RESULT_IN_PROGRESS,
    BOOT_IMAGE_AUTH_RESULT_AUTHENTIC,
    BOOT_IMAGE_AUTH_RESULT_INVALID_CONFIGURATION,
    BOOT_IMAGE_AUTH_RESULT_NO_TRUSTED_KEY,
    BOOT_IMAGE_AUTH_RESULT_INVALID_ARGUMENT,
    BOOT_IMAGE_AUTH_RESULT_NOT_READY,
    BOOT_IMAGE_AUTH_RESULT_BUSY,
    BOOT_IMAGE_AUTH_RESULT_UNSUPPORTED_ALGORITHM,
    BOOT_IMAGE_AUTH_RESULT_UNKNOWN_KEY,
    BOOT_IMAGE_AUTH_RESULT_TARGET_MISMATCH,
    BOOT_IMAGE_AUTH_RESULT_LENGTH_REJECTED,
    BOOT_IMAGE_AUTH_RESULT_SIGNATURE_INVALID,
    BOOT_IMAGE_AUTH_RESULT_SOURCE_FAILURE,
    BOOT_IMAGE_AUTH_RESULT_CRC_MISMATCH,
    BOOT_IMAGE_AUTH_RESULT_SHA_MISMATCH,
    BOOT_IMAGE_AUTH_RESULT_INTERNAL_ERROR
} BootImageAuthenticatorResult;

/** @brief Cached diagnostics for the singleton authentication worker. */
typedef struct
{
    bool initialized;
    bool ready;
    bool identity_ready;
    bool signature_valid;
    BootImageAuthenticatorState state;
    BootImageAuthenticatorResult last_result;
    uint8_t trusted_key_count;
    uint8_t active_key_id;
    uint32_t expected_target_id;
    uint32_t source_generation;
    uint32_t image_length;
    uint32_t image_offset;
    uint32_t computed_crc32;
    uint32_t initialization_attempts;
    uint32_t start_requests;
    uint32_t accepted_starts;
    uint32_t signature_attempts;
    uint32_t valid_signatures;
    uint32_t image_read_attempts;
    uint32_t successful_image_reads;
    uint32_t bytes_hashed;
    uint32_t authentic_images;
    uint32_t policy_rejections;
    uint32_t source_failures;
    uint32_t crc_failures;
    uint32_t sha_failures;
    uint32_t busy_rejections;
    uint32_t internal_failures;
} BootImageAuthenticatorSnapshot;

/** @brief Initializes immutable key/target policy. */
bool BootImageAuthenticator_Init(
    const SignedImageVerifierConfiguration *configuration
);

/** @brief Starts authentication without reading image bytes. */
bool BootImageAuthenticator_Start(
    const StagedImageManifest *manifest,
    uint32_t source_generation,
    const BootImageAuthenticatorSource *source
);

/** @brief Advances one signature step or one bounded image-read step. */
void BootImageAuthenticator_Process(void);

/** @brief Copies the authenticated identity only after complete success. */
bool BootImageAuthenticator_GetIdentity(BootImageIdentity *identity);

/** @brief Copies cached diagnostics without reading the source. */
bool BootImageAuthenticator_GetSnapshot(
    BootImageAuthenticatorSnapshot *snapshot
);

/** @brief Converts state to a stable English string. */
const char *BootImageAuthenticator_StateToString(
    BootImageAuthenticatorState state
);

/** @brief Converts result to a stable English string. */
const char *BootImageAuthenticator_ResultToString(
    BootImageAuthenticatorResult result
);

#endif /* BOOT_IMAGE_AUTHENTICATOR_H */
