/**
 * @file signed_image_verifier.h
 * @brief Defines signed staged-image authentication and content verification.
 */

#ifndef SIGNED_IMAGE_VERIFIER_H
#define SIGNED_IMAGE_VERIFIER_H

#include "staged_image_storage.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Signed-image policy 1.0 Ed25519 algorithm identifier. */
#define SIGNED_IMAGE_ALGORITHM_ED25519 1U

/** @brief Maximum immutable public keys in one firmware trust store. */
#define SIGNED_IMAGE_MAX_TRUSTED_KEYS 4U

/** @brief Ed25519 public-key size. */
#define SIGNED_IMAGE_PUBLIC_KEY_LENGTH 32U

/** @brief Exact canonical message length. */
#define SIGNED_IMAGE_MESSAGE_LENGTH 66U

/** @brief One immutable signing-key trust entry. */
typedef struct
{
    uint8_t algorithm;
    uint8_t key_id;
    uint8_t public_key[SIGNED_IMAGE_PUBLIC_KEY_LENGTH];
} SignedImageTrustedKey;

/** @brief Fixed verifier configuration retained by immutable pointer. */
typedef struct
{
    const SignedImageTrustedKey *trusted_keys;
    size_t trusted_key_count;
    uint32_t expected_target_id;
} SignedImageVerifierConfiguration;

/** @brief Cooperative verification phase. */
typedef enum
{
    SIGNED_IMAGE_STATE_DISABLED = 0,
    SIGNED_IMAGE_STATE_IDLE,
    SIGNED_IMAGE_STATE_VERIFYING_SIGNATURE,
    SIGNED_IMAGE_STATE_HASHING,
    SIGNED_IMAGE_STATE_AUTHENTIC,
    SIGNED_IMAGE_STATE_REJECTED,
    SIGNED_IMAGE_STATE_FAILED,
    SIGNED_IMAGE_STATE_CANCELLED
} SignedImageVerifierState;

/** @brief Stable result of the latest request or operation. */
typedef enum
{
    SIGNED_IMAGE_RESULT_NONE = 0,
    SIGNED_IMAGE_RESULT_READY,
    SIGNED_IMAGE_RESULT_IN_PROGRESS,
    SIGNED_IMAGE_RESULT_AUTHENTIC,
    SIGNED_IMAGE_RESULT_INVALID_CONFIGURATION,
    SIGNED_IMAGE_RESULT_NO_TRUSTED_KEY,
    SIGNED_IMAGE_RESULT_INVALID_ARGUMENT,
    SIGNED_IMAGE_RESULT_NOT_READY,
    SIGNED_IMAGE_RESULT_BUSY,
    SIGNED_IMAGE_RESULT_UNSUPPORTED_ALGORITHM,
    SIGNED_IMAGE_RESULT_UNKNOWN_KEY,
    SIGNED_IMAGE_RESULT_TARGET_MISMATCH,
    SIGNED_IMAGE_RESULT_SIGNATURE_INVALID,
    SIGNED_IMAGE_RESULT_CONTENT_CRC_MISMATCH,
    SIGNED_IMAGE_RESULT_CONTENT_SHA_MISMATCH,
    SIGNED_IMAGE_RESULT_MEDIA_FAILURE,
    SIGNED_IMAGE_RESULT_STORAGE_CHANGED,
    SIGNED_IMAGE_RESULT_CANCELLED,
    SIGNED_IMAGE_RESULT_INTERNAL_ERROR
} SignedImageVerifierResult;

/** @brief Cached media-free verification diagnostics. */
typedef struct
{
    bool initialized;
    bool ready;
    bool read_lease_held;
    bool signature_valid;
    bool content_valid;
    SignedImageVerifierState state;
    SignedImageVerifierResult last_result;
    StagedImageSlot slot;
    uint8_t algorithm;
    uint8_t key_id;
    uint8_t trusted_key_count;
    uint32_t expected_target_id;
    uint32_t generation;
    uint32_t firmware_version;
    uint32_t image_length;
    uint32_t image_offset;
    uint32_t computed_crc32;
    uint8_t computed_sha256[STAGED_IMAGE_SHA256_LENGTH];
    uint32_t initialization_attempts;
    uint32_t start_requests;
    uint32_t accepted_starts;
    uint32_t signature_attempts;
    uint32_t valid_signatures;
    uint32_t signature_failures;
    uint32_t read_attempts;
    uint32_t successful_reads;
    uint32_t bytes_hashed;
    uint32_t authentic_images;
    uint32_t crc_failures;
    uint32_t sha_failures;
    uint32_t media_failures;
    uint32_t storage_change_failures;
    uint32_t busy_rejections;
    uint32_t policy_rejections;
    uint32_t cancel_requests;
} SignedImageVerifierSnapshot;

/** @brief Initializes immutable public-key and target policy. */
bool SignedImageVerifier_Init(
    const SignedImageVerifierConfiguration *configuration
);

/** @brief Starts verification of one committed staged slot. */
bool SignedImageVerifier_Start(StagedImageSlot slot);

/** @brief Advances one signature or bounded image-hash step. */
void SignedImageVerifier_Process(void);

/** @brief Cancels an active pre-completion verification. */
bool SignedImageVerifier_Cancel(void);

/** @brief Reports whether at least one valid trusted key is configured. */
bool SignedImageVerifier_IsReady(void);

/** @brief Copies cached verification diagnostics without media access. */
bool SignedImageVerifier_GetSnapshot(
    SignedImageVerifierSnapshot *snapshot
);

/** @brief Builds the exact signed-image policy 1.0 canonical message. */
bool SignedImageVerifier_BuildMessage(
    const StagedImageManifest *manifest,
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH]
);

/** @brief Verifies one manifest signature against one exact trust entry. */
bool SignedImageVerifier_VerifyManifestSignature(
    const StagedImageManifest *manifest,
    const SignedImageTrustedKey *trusted_key
);

/** @brief Converts a verifier state to a stable English string. */
const char *SignedImageVerifier_StateToString(
    SignedImageVerifierState state
);

/** @brief Converts a verifier result to a stable English string. */
const char *SignedImageVerifier_ResultToString(
    SignedImageVerifierResult result
);

_Static_assert(
    STAGED_IMAGE_SIGNATURE_LENGTH == 64U,
    "Signed-image policy requires 64-byte signatures"
);
_Static_assert(
    STAGED_IMAGE_SHA256_LENGTH == 32U,
    "Signed-image policy requires 32-byte SHA-256"
);

#endif /* SIGNED_IMAGE_VERIFIER_H */
