/**
 * @file signed_image_verifier.c
 * @brief Authenticates signed metadata and rescans staged NOR content.
 */

#include "signed_image_verifier.h"

#include "monocypher-ed25519.h"
#include "nor_flash_device.h"
#include "sha256.h"

#include <limits.h>
#include <string.h>

#ifndef SIGNED_IMAGE_VERIFIER_COUNTER_MAX
#define SIGNED_IMAGE_VERIFIER_COUNTER_MAX UINT32_MAX
#endif

#define SIGNED_IMAGE_CRC_INITIAL 0xFFFFFFFFUL

static const uint8_t signature_domain[16] =
{
    'I', 'C', 'U', 'P', '-', 'S', 'I', 'G',
    'N', '-', 'V', '1', 0U, 0U, 0U, 0U
};

static SignedImageVerifierConfiguration verifier_configuration;
static SignedImageVerifierSnapshot verifier_snapshot;
static StagedImageManifest active_manifest;
static SignedImageTrustedKey active_key;
static Sha256Context sha256_context;
static uint8_t read_buffer[NOR_FLASH_DEVICE_PAGE_SIZE];
static uint32_t active_image_address;
static uint32_t crc_accumulator;

_Static_assert(
    sizeof(signature_domain) + 50U == SIGNED_IMAGE_MESSAGE_LENGTH,
    "Canonical signed-image message length is inconsistent"
);
_Static_assert(
    NOR_FLASH_DEVICE_PAGE_SIZE == 256U,
    "Verifier read buffer must match the NOR bounded-read limit"
);

static void SignedImageVerifier_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)SIGNED_IMAGE_VERIFIER_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void SignedImageVerifier_Add(uint32_t *counter, size_t value)
{
    const uint32_t maximum =
        (uint32_t)SIGNED_IMAGE_VERIFIER_COUNTER_MAX;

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

static void SignedImageVerifier_WriteU32(
    uint8_t *destination,
    uint32_t value
)
{
    destination[0] = (uint8_t)value;
    destination[1] = (uint8_t)(value >> 8U);
    destination[2] = (uint8_t)(value >> 16U);
    destination[3] = (uint8_t)(value >> 24U);
}

static bool SignedImageVerifier_IsUniformKey(
    const uint8_t *public_key,
    uint8_t value
)
{
    uint8_t difference = 0U;

    for (size_t index = 0U;
         index < SIGNED_IMAGE_PUBLIC_KEY_LENGTH;
         index++)
    {
        difference |= (uint8_t)(public_key[index] ^ value);
    }

    return difference == 0U;
}

static bool SignedImageVerifier_ConfigurationIsValid(
    const SignedImageVerifierConfiguration *configuration
)
{
    if ((configuration == NULL) ||
        (configuration->expected_target_id == 0U) ||
        (configuration->trusted_key_count >
         SIGNED_IMAGE_MAX_TRUSTED_KEYS) ||
        ((configuration->trusted_key_count != 0U) &&
         (configuration->trusted_keys == NULL)))
    {
        return false;
    }

    for (size_t index = 0U;
         index < configuration->trusted_key_count;
         index++)
    {
        const SignedImageTrustedKey *key =
            &configuration->trusted_keys[index];
        if ((key->algorithm != SIGNED_IMAGE_ALGORITHM_ED25519) ||
            (key->key_id == 0U) || (key->key_id == 0xFFU) ||
            SignedImageVerifier_IsUniformKey(key->public_key, 0x00U) ||
            SignedImageVerifier_IsUniformKey(key->public_key, 0xFFU))
        {
            return false;
        }

        for (size_t prior = 0U; prior < index; prior++)
        {
            if (configuration->trusted_keys[prior].key_id == key->key_id)
            {
                return false;
            }
        }
    }

    return true;
}

static const SignedImageTrustedKey *SignedImageVerifier_FindKey(
    uint8_t algorithm,
    uint8_t key_id
)
{
    for (size_t index = 0U;
         index < verifier_configuration.trusted_key_count;
         index++)
    {
        const SignedImageTrustedKey *key =
            &verifier_configuration.trusted_keys[index];
        if ((key->algorithm == algorithm) && (key->key_id == key_id))
        {
            return key;
        }
    }

    return NULL;
}

static uint32_t SignedImageVerifier_UpdateCrc32(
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
            crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
        }
    }

    return crc;
}

static bool SignedImageVerifier_Equal32(
    const uint8_t left[STAGED_IMAGE_SHA256_LENGTH],
    const uint8_t right[STAGED_IMAGE_SHA256_LENGTH]
)
{
    uint8_t difference = 0U;

    for (size_t index = 0U;
         index < STAGED_IMAGE_SHA256_LENGTH;
         index++)
    {
        difference |= (uint8_t)(left[index] ^ right[index]);
    }

    return difference == 0U;
}

static void SignedImageVerifier_ClearActive(void)
{
    memset(&active_manifest, 0, sizeof(active_manifest));
    memset(&active_key, 0, sizeof(active_key));
    memset(&sha256_context, 0, sizeof(sha256_context));
    memset(read_buffer, 0, sizeof(read_buffer));
    active_image_address = 0U;
    crc_accumulator = SIGNED_IMAGE_CRC_INITIAL;
}

static bool SignedImageVerifier_ReleaseLease(void)
{
    if (verifier_snapshot.read_lease_held)
    {
        if (!StagedImageStorage_ReleaseReadLease(verifier_snapshot.slot) &&
            StagedImageStorage_IsReadLeaseHeld(verifier_snapshot.slot))
        {
            return false;
        }
        verifier_snapshot.read_lease_held = false;
    }
    return true;
}

static void SignedImageVerifier_Finish(
    SignedImageVerifierState state,
    SignedImageVerifierResult result
)
{
    if (!SignedImageVerifier_ReleaseLease())
    {
        state = SIGNED_IMAGE_STATE_FAILED;
        result = SIGNED_IMAGE_RESULT_INTERNAL_ERROR;
    }
    memset(&sha256_context, 0, sizeof(sha256_context));
    memset(read_buffer, 0, sizeof(read_buffer));
    memset(&active_key, 0, sizeof(active_key));
    verifier_snapshot.state = state;
    verifier_snapshot.last_result = result;
}

static bool SignedImageVerifier_StorageStillStable(void)
{
    StagedImageStorageSnapshot storage_snapshot;

    return StagedImageStorage_GetSnapshot(&storage_snapshot) &&
           storage_snapshot.ready &&
           storage_snapshot.read_lease_active &&
           (storage_snapshot.read_lease_slot == verifier_snapshot.slot) &&
           (storage_snapshot.phase == STAGED_IMAGE_PHASE_IDLE) &&
           !storage_snapshot.low_level_operation_pending &&
           StagedImageStorage_IsReadLeaseHeld(verifier_snapshot.slot);
}

bool SignedImageVerifier_BuildMessage(
    const StagedImageManifest *manifest,
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH]
)
{
    if ((manifest == NULL) || (message == NULL) ||
        (manifest->signature_algorithm !=
         SIGNED_IMAGE_ALGORITHM_ED25519) ||
        (manifest->signing_key_id == 0U) ||
        (manifest->signing_key_id == 0xFFU) ||
        (manifest->firmware_version == 0U) ||
        (manifest->target_id == 0U) ||
        (manifest->image_length == 0U) ||
        (manifest->image_length > STAGED_IMAGE_MAX_LENGTH_BYTES))
    {
        return false;
    }

    memcpy(message, signature_domain, sizeof(signature_domain));
    message[16] = manifest->signature_algorithm;
    message[17] = manifest->signing_key_id;
    SignedImageVerifier_WriteU32(&message[18], manifest->firmware_version);
    SignedImageVerifier_WriteU32(&message[22], manifest->target_id);
    SignedImageVerifier_WriteU32(&message[26], manifest->image_length);
    SignedImageVerifier_WriteU32(&message[30], manifest->image_crc32);
    memcpy(&message[34],
           manifest->image_sha256,
           STAGED_IMAGE_SHA256_LENGTH);
    return true;
}

bool SignedImageVerifier_VerifyManifestSignature(
    const StagedImageManifest *manifest,
    const SignedImageTrustedKey *trusted_key
)
{
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH];

    if ((trusted_key == NULL) ||
        (trusted_key->algorithm != SIGNED_IMAGE_ALGORITHM_ED25519) ||
        (trusted_key->key_id == 0U) || (trusted_key->key_id == 0xFFU) ||
        SignedImageVerifier_IsUniformKey(trusted_key->public_key, 0x00U) ||
        SignedImageVerifier_IsUniformKey(trusted_key->public_key, 0xFFU) ||
        (manifest == NULL) ||
        (manifest->signature_algorithm != trusted_key->algorithm) ||
        (manifest->signing_key_id != trusted_key->key_id) ||
        !SignedImageVerifier_BuildMessage(manifest, message))
    {
        return false;
    }

    const bool valid =
        crypto_ed25519_check(
            manifest->signature,
            trusted_key->public_key,
            message,
            sizeof(message)
        ) == 0;
    memset(message, 0, sizeof(message));
    return valid;
}

bool SignedImageVerifier_Init(
    const SignedImageVerifierConfiguration *configuration
)
{
    const uint32_t prior_attempts =
        verifier_snapshot.initialization_attempts;

    if (verifier_snapshot.read_lease_held)
    {
        (void)SignedImageVerifier_ReleaseLease();
    }

    memset(&verifier_snapshot, 0, sizeof(verifier_snapshot));
    memset(&verifier_configuration, 0, sizeof(verifier_configuration));
    SignedImageVerifier_ClearActive();
    verifier_snapshot.initialized = true;
    verifier_snapshot.state = SIGNED_IMAGE_STATE_DISABLED;
    verifier_snapshot.slot = STAGED_IMAGE_SLOT_NONE;
    verifier_snapshot.initialization_attempts = prior_attempts;
    SignedImageVerifier_Increment(
        &verifier_snapshot.initialization_attempts
    );

    if (!SignedImageVerifier_ConfigurationIsValid(configuration))
    {
        verifier_snapshot.last_result =
            SIGNED_IMAGE_RESULT_INVALID_CONFIGURATION;
        return false;
    }

    verifier_configuration = *configuration;
    verifier_snapshot.expected_target_id =
        configuration->expected_target_id;
    verifier_snapshot.trusted_key_count =
        (uint8_t)configuration->trusted_key_count;
    verifier_snapshot.state = SIGNED_IMAGE_STATE_IDLE;

    if (configuration->trusted_key_count == 0U)
    {
        verifier_snapshot.last_result =
            SIGNED_IMAGE_RESULT_NO_TRUSTED_KEY;
        return true;
    }

    verifier_snapshot.ready = true;
    verifier_snapshot.last_result = SIGNED_IMAGE_RESULT_READY;
    return true;
}

bool SignedImageVerifier_Start(StagedImageSlot slot)
{
    StagedImageStorageSnapshot storage_snapshot;
    StagedImageSlotInfo slot_information;
    uint32_t image_length = 0U;
    const SignedImageTrustedKey *trusted_key;

    SignedImageVerifier_Increment(&verifier_snapshot.start_requests);

    if ((verifier_snapshot.state ==
         SIGNED_IMAGE_STATE_VERIFYING_SIGNATURE) ||
        (verifier_snapshot.state == SIGNED_IMAGE_STATE_HASHING))
    {
        SignedImageVerifier_Increment(&verifier_snapshot.busy_rejections);
        verifier_snapshot.last_result = SIGNED_IMAGE_RESULT_BUSY;
        return false;
    }

    verifier_snapshot.signature_valid = false;
    verifier_snapshot.content_valid = false;
    verifier_snapshot.slot = STAGED_IMAGE_SLOT_NONE;
    verifier_snapshot.algorithm = 0U;
    verifier_snapshot.key_id = 0U;
    verifier_snapshot.generation = 0U;
    verifier_snapshot.firmware_version = 0U;
    verifier_snapshot.image_length = 0U;
    verifier_snapshot.image_offset = 0U;
    verifier_snapshot.computed_crc32 = 0U;
    memset(verifier_snapshot.computed_sha256,
           0,
           sizeof(verifier_snapshot.computed_sha256));
    SignedImageVerifier_ClearActive();
    verifier_snapshot.state = SIGNED_IMAGE_STATE_IDLE;

    if (!verifier_snapshot.ready)
    {
        verifier_snapshot.last_result =
            (verifier_snapshot.initialized &&
             (verifier_configuration.expected_target_id != 0U) &&
             (verifier_configuration.trusted_key_count == 0U)) ?
                SIGNED_IMAGE_RESULT_NO_TRUSTED_KEY :
                SIGNED_IMAGE_RESULT_NOT_READY;
        if (verifier_configuration.expected_target_id == 0U)
        {
            verifier_snapshot.state = SIGNED_IMAGE_STATE_DISABLED;
        }
        return false;
    }

    if ((slot != STAGED_IMAGE_SLOT_A) &&
        (slot != STAGED_IMAGE_SLOT_B))
    {
        verifier_snapshot.last_result =
            SIGNED_IMAGE_RESULT_INVALID_ARGUMENT;
        SignedImageVerifier_Increment(&verifier_snapshot.policy_rejections);
        return false;
    }

    if (!StagedImageStorage_GetSnapshot(&storage_snapshot) ||
        !storage_snapshot.ready ||
        (storage_snapshot.phase != STAGED_IMAGE_PHASE_IDLE) ||
        storage_snapshot.low_level_operation_pending ||
        !StagedImageStorage_GetSlot(slot, &slot_information) ||
        !slot_information.manifest_valid)
    {
        verifier_snapshot.last_result = SIGNED_IMAGE_RESULT_NOT_READY;
        return false;
    }

    if (slot_information.manifest.signature_algorithm !=
        SIGNED_IMAGE_ALGORITHM_ED25519)
    {
        verifier_snapshot.last_result =
            SIGNED_IMAGE_RESULT_UNSUPPORTED_ALGORITHM;
        SignedImageVerifier_Increment(&verifier_snapshot.policy_rejections);
        return false;
    }

    if (slot_information.manifest.target_id !=
        verifier_configuration.expected_target_id)
    {
        verifier_snapshot.last_result =
            SIGNED_IMAGE_RESULT_TARGET_MISMATCH;
        SignedImageVerifier_Increment(&verifier_snapshot.policy_rejections);
        return false;
    }

    trusted_key = SignedImageVerifier_FindKey(
        slot_information.manifest.signature_algorithm,
        slot_information.manifest.signing_key_id
    );
    if (trusted_key == NULL)
    {
        verifier_snapshot.last_result = SIGNED_IMAGE_RESULT_UNKNOWN_KEY;
        SignedImageVerifier_Increment(&verifier_snapshot.policy_rejections);
        return false;
    }

    if (!StagedImageStorage_AcquireReadLease(slot) ||
        !StagedImageStorage_GetSlot(slot, &slot_information) ||
        !StagedImageStorage_GetLeasedImageRange(
            slot,
            &active_image_address,
            &image_length))
    {
        if (StagedImageStorage_IsReadLeaseHeld(slot))
        {
            (void)StagedImageStorage_ReleaseReadLease(slot);
        }
        verifier_snapshot.last_result = SIGNED_IMAGE_RESULT_BUSY;
        SignedImageVerifier_Increment(&verifier_snapshot.busy_rejections);
        return false;
    }

    if ((image_length != slot_information.manifest.image_length) ||
        (image_length == 0U) ||
        (image_length > STAGED_IMAGE_MAX_LENGTH_BYTES))
    {
        (void)StagedImageStorage_ReleaseReadLease(slot);
        verifier_snapshot.last_result =
            SIGNED_IMAGE_RESULT_STORAGE_CHANGED;
        SignedImageVerifier_Increment(
            &verifier_snapshot.storage_change_failures
        );
        return false;
    }

    active_manifest = slot_information.manifest;
    active_key = *trusted_key;
    verifier_snapshot.read_lease_held = true;
    verifier_snapshot.slot = slot;
    verifier_snapshot.algorithm = active_manifest.signature_algorithm;
    verifier_snapshot.key_id = active_manifest.signing_key_id;
    verifier_snapshot.generation = slot_information.generation;
    verifier_snapshot.firmware_version = active_manifest.firmware_version;
    verifier_snapshot.image_length = active_manifest.image_length;
    verifier_snapshot.state = SIGNED_IMAGE_STATE_VERIFYING_SIGNATURE;
    verifier_snapshot.last_result = SIGNED_IMAGE_RESULT_IN_PROGRESS;
    SignedImageVerifier_Increment(&verifier_snapshot.accepted_starts);
    return true;
}

static void SignedImageVerifier_ProcessSignature(void)
{
    SignedImageVerifier_Increment(&verifier_snapshot.signature_attempts);

    if (!SignedImageVerifier_StorageStillStable())
    {
        SignedImageVerifier_Increment(
            &verifier_snapshot.storage_change_failures
        );
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_FAILED,
            SIGNED_IMAGE_RESULT_STORAGE_CHANGED
        );
        return;
    }

    if (!SignedImageVerifier_VerifyManifestSignature(
            &active_manifest,
            &active_key))
    {
        SignedImageVerifier_Increment(&verifier_snapshot.signature_failures);
        SignedImageVerifier_Increment(&verifier_snapshot.policy_rejections);
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_REJECTED,
            SIGNED_IMAGE_RESULT_SIGNATURE_INVALID
        );
        return;
    }

    if (!Sha256_Init(&sha256_context))
    {
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_FAILED,
            SIGNED_IMAGE_RESULT_INTERNAL_ERROR
        );
        return;
    }

    crc_accumulator = SIGNED_IMAGE_CRC_INITIAL;
    verifier_snapshot.signature_valid = true;
    verifier_snapshot.state = SIGNED_IMAGE_STATE_HASHING;
    SignedImageVerifier_Increment(&verifier_snapshot.valid_signatures);
}

static void SignedImageVerifier_ProcessContent(void)
{
    if (!SignedImageVerifier_StorageStillStable() ||
        (verifier_snapshot.image_offset >=
         verifier_snapshot.image_length))
    {
        SignedImageVerifier_Increment(
            &verifier_snapshot.storage_change_failures
        );
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_FAILED,
            SIGNED_IMAGE_RESULT_STORAGE_CHANGED
        );
        return;
    }

    uint32_t remaining =
        verifier_snapshot.image_length - verifier_snapshot.image_offset;
    size_t read_length = (remaining > sizeof(read_buffer)) ?
        sizeof(read_buffer) : (size_t)remaining;
    SignedImageVerifier_Increment(&verifier_snapshot.read_attempts);

    if (!NorFlashDevice_Read(
            active_image_address + verifier_snapshot.image_offset,
            read_buffer,
            read_length))
    {
        SignedImageVerifier_Increment(&verifier_snapshot.media_failures);
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_FAILED,
            SIGNED_IMAGE_RESULT_MEDIA_FAILURE
        );
        return;
    }

    if (!Sha256_Update(&sha256_context, read_buffer, read_length))
    {
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_FAILED,
            SIGNED_IMAGE_RESULT_INTERNAL_ERROR
        );
        return;
    }

    crc_accumulator = SignedImageVerifier_UpdateCrc32(
        crc_accumulator,
        read_buffer,
        read_length
    );
    verifier_snapshot.image_offset += (uint32_t)read_length;
    SignedImageVerifier_Increment(&verifier_snapshot.successful_reads);
    SignedImageVerifier_Add(&verifier_snapshot.bytes_hashed, read_length);
    memset(read_buffer, 0, sizeof(read_buffer));

    if (verifier_snapshot.image_offset != verifier_snapshot.image_length)
    {
        return;
    }

    if (!Sha256_Final(
            &sha256_context,
            verifier_snapshot.computed_sha256))
    {
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_FAILED,
            SIGNED_IMAGE_RESULT_INTERNAL_ERROR
        );
        return;
    }

    verifier_snapshot.computed_crc32 =
        crc_accumulator ^ SIGNED_IMAGE_CRC_INITIAL;
    if (verifier_snapshot.computed_crc32 != active_manifest.image_crc32)
    {
        SignedImageVerifier_Increment(&verifier_snapshot.crc_failures);
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_REJECTED,
            SIGNED_IMAGE_RESULT_CONTENT_CRC_MISMATCH
        );
        return;
    }

    if (!SignedImageVerifier_Equal32(
            verifier_snapshot.computed_sha256,
            active_manifest.image_sha256))
    {
        SignedImageVerifier_Increment(&verifier_snapshot.sha_failures);
        SignedImageVerifier_Finish(
            SIGNED_IMAGE_STATE_REJECTED,
            SIGNED_IMAGE_RESULT_CONTENT_SHA_MISMATCH
        );
        return;
    }

    verifier_snapshot.content_valid = true;
    SignedImageVerifier_Increment(&verifier_snapshot.authentic_images);
    SignedImageVerifier_Finish(
        SIGNED_IMAGE_STATE_AUTHENTIC,
        SIGNED_IMAGE_RESULT_AUTHENTIC
    );
}

void SignedImageVerifier_Process(void)
{
    if (verifier_snapshot.state ==
        SIGNED_IMAGE_STATE_VERIFYING_SIGNATURE)
    {
        SignedImageVerifier_ProcessSignature();
    }
    else if (verifier_snapshot.state == SIGNED_IMAGE_STATE_HASHING)
    {
        SignedImageVerifier_ProcessContent();
    }
}

bool SignedImageVerifier_Cancel(void)
{
    SignedImageVerifier_Increment(&verifier_snapshot.cancel_requests);

    if ((verifier_snapshot.state !=
         SIGNED_IMAGE_STATE_VERIFYING_SIGNATURE) &&
        (verifier_snapshot.state != SIGNED_IMAGE_STATE_HASHING))
    {
        return false;
    }

    verifier_snapshot.signature_valid = false;
    verifier_snapshot.content_valid = false;
    SignedImageVerifier_Finish(
        SIGNED_IMAGE_STATE_CANCELLED,
        SIGNED_IMAGE_RESULT_CANCELLED
    );
    return true;
}

bool SignedImageVerifier_IsReady(void)
{
    return verifier_snapshot.ready;
}

bool SignedImageVerifier_GetSnapshot(
    SignedImageVerifierSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = verifier_snapshot;
    return true;
}

const char *SignedImageVerifier_StateToString(
    SignedImageVerifierState state
)
{
    switch (state)
    {
        case SIGNED_IMAGE_STATE_IDLE:
            return "IDLE";
        case SIGNED_IMAGE_STATE_VERIFYING_SIGNATURE:
            return "VERIFYING_SIGNATURE";
        case SIGNED_IMAGE_STATE_HASHING:
            return "HASHING";
        case SIGNED_IMAGE_STATE_AUTHENTIC:
            return "AUTHENTIC";
        case SIGNED_IMAGE_STATE_REJECTED:
            return "REJECTED";
        case SIGNED_IMAGE_STATE_FAILED:
            return "FAILED";
        case SIGNED_IMAGE_STATE_CANCELLED:
            return "CANCELLED";
        case SIGNED_IMAGE_STATE_DISABLED:
        default:
            return "DISABLED";
    }
}

const char *SignedImageVerifier_ResultToString(
    SignedImageVerifierResult result
)
{
    switch (result)
    {
        case SIGNED_IMAGE_RESULT_READY:
            return "READY";
        case SIGNED_IMAGE_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";
        case SIGNED_IMAGE_RESULT_AUTHENTIC:
            return "AUTHENTIC";
        case SIGNED_IMAGE_RESULT_INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case SIGNED_IMAGE_RESULT_NO_TRUSTED_KEY:
            return "NO_TRUSTED_KEY";
        case SIGNED_IMAGE_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";
        case SIGNED_IMAGE_RESULT_NOT_READY:
            return "NOT_READY";
        case SIGNED_IMAGE_RESULT_BUSY:
            return "BUSY";
        case SIGNED_IMAGE_RESULT_UNSUPPORTED_ALGORITHM:
            return "UNSUPPORTED_ALGORITHM";
        case SIGNED_IMAGE_RESULT_UNKNOWN_KEY:
            return "UNKNOWN_KEY";
        case SIGNED_IMAGE_RESULT_TARGET_MISMATCH:
            return "TARGET_MISMATCH";
        case SIGNED_IMAGE_RESULT_SIGNATURE_INVALID:
            return "SIGNATURE_INVALID";
        case SIGNED_IMAGE_RESULT_CONTENT_CRC_MISMATCH:
            return "CONTENT_CRC_MISMATCH";
        case SIGNED_IMAGE_RESULT_CONTENT_SHA_MISMATCH:
            return "CONTENT_SHA_MISMATCH";
        case SIGNED_IMAGE_RESULT_MEDIA_FAILURE:
            return "MEDIA_FAILURE";
        case SIGNED_IMAGE_RESULT_STORAGE_CHANGED:
            return "STORAGE_CHANGED";
        case SIGNED_IMAGE_RESULT_CANCELLED:
            return "CANCELLED";
        case SIGNED_IMAGE_RESULT_INTERNAL_ERROR:
            return "INTERNAL_ERROR";
        case SIGNED_IMAGE_RESULT_NONE:
        default:
            return "NONE";
    }
}
