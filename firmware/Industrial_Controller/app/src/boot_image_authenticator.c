/**
 * @file boot_image_authenticator.c
 * @brief Implements source-independent signed image authentication.
 */

#include "boot_image_authenticator.h"

#include "boot_policy.h"
#include "monocypher-ed25519.h"
#include "sha256.h"

#include <limits.h>
#include <string.h>

#ifndef BOOT_IMAGE_AUTHENTICATOR_COUNTER_MAX
#define BOOT_IMAGE_AUTHENTICATOR_COUNTER_MAX UINT32_MAX
#endif

#define BOOT_IMAGE_AUTH_CRC_INITIAL 0xFFFFFFFFUL

static const uint8_t boot_image_signature_domain[16] =
{
    'I', 'C', 'U', 'P', '-', 'S', 'I', 'G',
    'N', '-', 'V', '1', 0U, 0U, 0U, 0U
};

static SignedImageVerifierConfiguration auth_configuration;
static BootImageAuthenticatorSource active_source;
static StagedImageManifest active_manifest;
static BootImageIdentity authenticated_identity;
static BootImageAuthenticatorSnapshot auth_snapshot;
static Sha256Context auth_sha256;
static uint8_t auth_buffer[BOOT_IMAGE_AUTHENTICATOR_CHUNK_SIZE];
static uint32_t auth_crc;

_Static_assert(
    BOOT_IMAGE_AUTHENTICATOR_CHUNK_SIZE == 256U,
    "Boot image authentication chunk changed"
);
_Static_assert(
    SHA256_DIGEST_LENGTH == BOOT_IMAGE_SHA256_LENGTH,
    "Boot identity and SHA-256 lengths differ"
);
_Static_assert(
    sizeof(boot_image_signature_domain) + 50U ==
        SIGNED_IMAGE_MESSAGE_LENGTH,
    "Signed-image canonical message length changed"
);

static void BootImageAuthenticator_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)BOOT_IMAGE_AUTHENTICATOR_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void BootImageAuthenticator_Add(uint32_t *counter, size_t value)
{
    const uint32_t maximum =
        (uint32_t)BOOT_IMAGE_AUTHENTICATOR_COUNTER_MAX;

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

static bool BootImageAuthenticator_IsUniform(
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

static bool BootImageAuthenticator_ConfigurationIsValid(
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
            BootImageAuthenticator_IsUniform(
                key->public_key,
                SIGNED_IMAGE_PUBLIC_KEY_LENGTH,
                0U) ||
            BootImageAuthenticator_IsUniform(
                key->public_key,
                SIGNED_IMAGE_PUBLIC_KEY_LENGTH,
                0xFFU))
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

static const SignedImageTrustedKey *BootImageAuthenticator_FindKey(
    uint8_t algorithm,
    uint8_t key_id
)
{
    for (size_t index = 0U;
         index < auth_configuration.trusted_key_count;
         index++)
    {
        const SignedImageTrustedKey *key =
            &auth_configuration.trusted_keys[index];
        if ((key->algorithm == algorithm) && (key->key_id == key_id))
        {
            return key;
        }
    }
    return NULL;
}

static void BootImageAuthenticator_WriteU32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U);
    data[3] = (uint8_t)(value >> 24U);
}

static bool BootImageAuthenticator_VerifySignature(
    const StagedImageManifest *manifest,
    const SignedImageTrustedKey *key
)
{
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH];

    if ((manifest == NULL) || (key == NULL) ||
        (manifest->signature_algorithm != key->algorithm) ||
        (manifest->signing_key_id != key->key_id) ||
        (manifest->firmware_version == 0U) ||
        (manifest->target_id == 0U) ||
        (manifest->image_length == 0U) ||
        (manifest->image_length > STAGED_IMAGE_MAX_LENGTH_BYTES))
    {
        return false;
    }

    memcpy(message,
           boot_image_signature_domain,
           sizeof(boot_image_signature_domain));
    message[16] = manifest->signature_algorithm;
    message[17] = manifest->signing_key_id;
    BootImageAuthenticator_WriteU32(&message[18],
                                    manifest->firmware_version);
    BootImageAuthenticator_WriteU32(&message[22], manifest->target_id);
    BootImageAuthenticator_WriteU32(&message[26], manifest->image_length);
    BootImageAuthenticator_WriteU32(&message[30], manifest->image_crc32);
    memcpy(&message[34],
           manifest->image_sha256,
           STAGED_IMAGE_SHA256_LENGTH);

    const bool valid = crypto_ed25519_check(
        manifest->signature,
        key->public_key,
        message,
        sizeof(message)
    ) == 0;
    memset(message, 0, sizeof(message));
    return valid;
}

static uint32_t BootImageAuthenticator_UpdateCrc32(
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

static bool BootImageAuthenticator_EqualDigest(
    const uint8_t *left,
    const uint8_t *right
)
{
    uint8_t difference = 0U;

    for (size_t index = 0U; index < BOOT_IMAGE_SHA256_LENGTH; index++)
    {
        difference |= (uint8_t)(left[index] ^ right[index]);
    }
    return difference == 0U;
}

static void BootImageAuthenticator_ClearActive(void)
{
    memset(&active_source, 0, sizeof(active_source));
    memset(&active_manifest, 0, sizeof(active_manifest));
    memset(&authenticated_identity, 0, sizeof(authenticated_identity));
    memset(&auth_sha256, 0, sizeof(auth_sha256));
    memset(auth_buffer, 0, sizeof(auth_buffer));
    auth_crc = BOOT_IMAGE_AUTH_CRC_INITIAL;
}

static void BootImageAuthenticator_Finish(
    BootImageAuthenticatorState state,
    BootImageAuthenticatorResult result
)
{
    memset(&auth_sha256, 0, sizeof(auth_sha256));
    memset(auth_buffer, 0, sizeof(auth_buffer));
    memset(&active_source, 0, sizeof(active_source));
    auth_snapshot.state = state;
    auth_snapshot.last_result = result;
}

bool BootImageAuthenticator_Init(
    const SignedImageVerifierConfiguration *configuration
)
{
    const uint32_t prior_attempts = auth_snapshot.initialization_attempts;

    memset(&auth_snapshot, 0, sizeof(auth_snapshot));
    memset(&auth_configuration, 0, sizeof(auth_configuration));
    BootImageAuthenticator_ClearActive();
    auth_snapshot.initialized = true;
    auth_snapshot.state = BOOT_IMAGE_AUTH_STATE_DISABLED;
    auth_snapshot.initialization_attempts = prior_attempts;
    BootImageAuthenticator_Increment(&auth_snapshot.initialization_attempts);

    if (!BootImageAuthenticator_ConfigurationIsValid(configuration))
    {
        auth_snapshot.last_result =
            BOOT_IMAGE_AUTH_RESULT_INVALID_CONFIGURATION;
        return false;
    }

    auth_configuration = *configuration;
    auth_snapshot.expected_target_id = configuration->expected_target_id;
    auth_snapshot.trusted_key_count =
        (uint8_t)configuration->trusted_key_count;
    auth_snapshot.state = BOOT_IMAGE_AUTH_STATE_IDLE;

    if (configuration->trusted_key_count == 0U)
    {
        auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_NO_TRUSTED_KEY;
        return true;
    }

    auth_snapshot.ready = true;
    auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_READY;
    return true;
}

bool BootImageAuthenticator_Start(
    const StagedImageManifest *manifest,
    uint32_t source_generation,
    const BootImageAuthenticatorSource *source
)
{
    BootImageAuthenticator_Increment(&auth_snapshot.start_requests);

    if ((auth_snapshot.state ==
         BOOT_IMAGE_AUTH_STATE_VERIFYING_SIGNATURE) ||
        (auth_snapshot.state == BOOT_IMAGE_AUTH_STATE_HASHING))
    {
        BootImageAuthenticator_Increment(&auth_snapshot.busy_rejections);
        auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_BUSY;
        return false;
    }

    auth_snapshot.identity_ready = false;
    auth_snapshot.signature_valid = false;
    auth_snapshot.active_key_id = 0U;
    auth_snapshot.source_generation = 0U;
    auth_snapshot.image_length = 0U;
    auth_snapshot.image_offset = 0U;
    auth_snapshot.computed_crc32 = 0U;
    BootImageAuthenticator_ClearActive();
    auth_snapshot.state = BOOT_IMAGE_AUTH_STATE_IDLE;

    if (!auth_snapshot.ready)
    {
        auth_snapshot.last_result =
            (auth_snapshot.initialized &&
             (auth_configuration.expected_target_id != 0U) &&
             (auth_configuration.trusted_key_count == 0U)) ?
                BOOT_IMAGE_AUTH_RESULT_NO_TRUSTED_KEY :
                BOOT_IMAGE_AUTH_RESULT_NOT_READY;
        return false;
    }
    if ((manifest == NULL) || (source == NULL) ||
        (source->read == NULL))
    {
        auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_INVALID_ARGUMENT;
        BootImageAuthenticator_Increment(&auth_snapshot.policy_rejections);
        return false;
    }
    if (manifest->signature_algorithm != SIGNED_IMAGE_ALGORITHM_ED25519)
    {
        auth_snapshot.last_result =
            BOOT_IMAGE_AUTH_RESULT_UNSUPPORTED_ALGORITHM;
        BootImageAuthenticator_Increment(&auth_snapshot.policy_rejections);
        return false;
    }
    if (manifest->target_id != auth_configuration.expected_target_id)
    {
        auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_TARGET_MISMATCH;
        BootImageAuthenticator_Increment(&auth_snapshot.policy_rejections);
        return false;
    }
    if ((manifest->image_length < BOOT_IMAGE_MIN_LENGTH_BYTES) ||
        (manifest->image_length > BOOT_IMAGE_MAX_LENGTH_BYTES))
    {
        auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_LENGTH_REJECTED;
        BootImageAuthenticator_Increment(&auth_snapshot.policy_rejections);
        return false;
    }

    const SignedImageTrustedKey *key = BootImageAuthenticator_FindKey(
        manifest->signature_algorithm,
        manifest->signing_key_id
    );
    if (key == NULL)
    {
        auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_UNKNOWN_KEY;
        BootImageAuthenticator_Increment(&auth_snapshot.policy_rejections);
        return false;
    }

    active_manifest = *manifest;
    active_source = *source;
    auth_snapshot.active_key_id = key->key_id;
    auth_snapshot.source_generation = source_generation;
    auth_snapshot.image_length = manifest->image_length;
    auth_snapshot.state = BOOT_IMAGE_AUTH_STATE_VERIFYING_SIGNATURE;
    auth_snapshot.last_result = BOOT_IMAGE_AUTH_RESULT_IN_PROGRESS;
    BootImageAuthenticator_Increment(&auth_snapshot.accepted_starts);
    return true;
}

static void BootImageAuthenticator_ProcessSignature(void)
{
    const SignedImageTrustedKey *key = BootImageAuthenticator_FindKey(
        active_manifest.signature_algorithm,
        active_manifest.signing_key_id
    );
    BootImageAuthenticator_Increment(&auth_snapshot.signature_attempts);

    if ((key == NULL) ||
        !BootImageAuthenticator_VerifySignature(&active_manifest, key))
    {
        auth_snapshot.state = BOOT_IMAGE_AUTH_STATE_REJECTED;
        auth_snapshot.last_result =
            BOOT_IMAGE_AUTH_RESULT_SIGNATURE_INVALID;
        return;
    }

    if (!Sha256_Init(&auth_sha256))
    {
        BootImageAuthenticator_Increment(&auth_snapshot.internal_failures);
        BootImageAuthenticator_Finish(
            BOOT_IMAGE_AUTH_STATE_FAILED,
            BOOT_IMAGE_AUTH_RESULT_INTERNAL_ERROR
        );
        return;
    }

    auth_snapshot.signature_valid = true;
    BootImageAuthenticator_Increment(&auth_snapshot.valid_signatures);
    auth_snapshot.state = BOOT_IMAGE_AUTH_STATE_HASHING;
}

static void BootImageAuthenticator_ProcessImage(void)
{
    const uint32_t remaining =
        auth_snapshot.image_length - auth_snapshot.image_offset;
    const size_t chunk_length =
        (remaining > BOOT_IMAGE_AUTHENTICATOR_CHUNK_SIZE) ?
            BOOT_IMAGE_AUTHENTICATOR_CHUNK_SIZE :
            (size_t)remaining;

    BootImageAuthenticator_Increment(&auth_snapshot.image_read_attempts);
    if ((chunk_length == 0U) ||
        !active_source.read(
            auth_snapshot.image_offset,
            auth_buffer,
            chunk_length,
            active_source.context))
    {
        BootImageAuthenticator_Increment(&auth_snapshot.source_failures);
        BootImageAuthenticator_Finish(
            BOOT_IMAGE_AUTH_STATE_FAILED,
            BOOT_IMAGE_AUTH_RESULT_SOURCE_FAILURE
        );
        return;
    }
    BootImageAuthenticator_Increment(&auth_snapshot.successful_image_reads);

    if (!Sha256_Update(&auth_sha256, auth_buffer, chunk_length))
    {
        BootImageAuthenticator_Increment(&auth_snapshot.internal_failures);
        BootImageAuthenticator_Finish(
            BOOT_IMAGE_AUTH_STATE_FAILED,
            BOOT_IMAGE_AUTH_RESULT_INTERNAL_ERROR
        );
        return;
    }

    auth_crc = BootImageAuthenticator_UpdateCrc32(
        auth_crc,
        auth_buffer,
        chunk_length
    );
    auth_snapshot.image_offset += (uint32_t)chunk_length;
    BootImageAuthenticator_Add(&auth_snapshot.bytes_hashed, chunk_length);
    memset(auth_buffer, 0, sizeof(auth_buffer));

    if (auth_snapshot.image_offset != auth_snapshot.image_length)
    {
        return;
    }

    uint8_t digest[BOOT_IMAGE_SHA256_LENGTH];
    if (!Sha256_Final(&auth_sha256, digest))
    {
        BootImageAuthenticator_Increment(&auth_snapshot.internal_failures);
        BootImageAuthenticator_Finish(
            BOOT_IMAGE_AUTH_STATE_FAILED,
            BOOT_IMAGE_AUTH_RESULT_INTERNAL_ERROR
        );
        return;
    }

    auth_snapshot.computed_crc32 = auth_crc ^ BOOT_IMAGE_AUTH_CRC_INITIAL;
    if (auth_snapshot.computed_crc32 != active_manifest.image_crc32)
    {
        BootImageAuthenticator_Increment(&auth_snapshot.crc_failures);
        memset(digest, 0, sizeof(digest));
        BootImageAuthenticator_Finish(
            BOOT_IMAGE_AUTH_STATE_REJECTED,
            BOOT_IMAGE_AUTH_RESULT_CRC_MISMATCH
        );
        return;
    }
    if (!BootImageAuthenticator_EqualDigest(
            digest,
            active_manifest.image_sha256))
    {
        BootImageAuthenticator_Increment(&auth_snapshot.sha_failures);
        memset(digest, 0, sizeof(digest));
        BootImageAuthenticator_Finish(
            BOOT_IMAGE_AUTH_STATE_REJECTED,
            BOOT_IMAGE_AUTH_RESULT_SHA_MISMATCH
        );
        return;
    }

    authenticated_identity.product_id = active_manifest.target_id;
    authenticated_identity.release_counter =
        active_manifest.firmware_version;
    authenticated_identity.image_length = active_manifest.image_length;
    authenticated_identity.image_crc32 = active_manifest.image_crc32;
    memcpy(authenticated_identity.image_sha256,
           active_manifest.image_sha256,
           BOOT_IMAGE_SHA256_LENGTH);
    memset(digest, 0, sizeof(digest));

    if (!BootPolicy_ImageIdentityIsValid(&authenticated_identity))
    {
        memset(&authenticated_identity, 0, sizeof(authenticated_identity));
        BootImageAuthenticator_Increment(&auth_snapshot.internal_failures);
        BootImageAuthenticator_Finish(
            BOOT_IMAGE_AUTH_STATE_FAILED,
            BOOT_IMAGE_AUTH_RESULT_INTERNAL_ERROR
        );
        return;
    }

    auth_snapshot.identity_ready = true;
    BootImageAuthenticator_Increment(&auth_snapshot.authentic_images);
    BootImageAuthenticator_Finish(
        BOOT_IMAGE_AUTH_STATE_AUTHENTIC,
        BOOT_IMAGE_AUTH_RESULT_AUTHENTIC
    );
}

void BootImageAuthenticator_Process(void)
{
    if (auth_snapshot.state == BOOT_IMAGE_AUTH_STATE_VERIFYING_SIGNATURE)
    {
        BootImageAuthenticator_ProcessSignature();
    }
    else if (auth_snapshot.state == BOOT_IMAGE_AUTH_STATE_HASHING)
    {
        BootImageAuthenticator_ProcessImage();
    }
}

bool BootImageAuthenticator_GetIdentity(BootImageIdentity *identity)
{
    if ((identity == NULL) || !auth_snapshot.identity_ready ||
        (auth_snapshot.state != BOOT_IMAGE_AUTH_STATE_AUTHENTIC))
    {
        return false;
    }
    *identity = authenticated_identity;
    return true;
}

bool BootImageAuthenticator_GetSnapshot(
    BootImageAuthenticatorSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = auth_snapshot;
    return true;
}

const char *BootImageAuthenticator_StateToString(
    BootImageAuthenticatorState state
)
{
    switch (state)
    {
        case BOOT_IMAGE_AUTH_STATE_DISABLED:
            return "DISABLED";
        case BOOT_IMAGE_AUTH_STATE_IDLE:
            return "IDLE";
        case BOOT_IMAGE_AUTH_STATE_VERIFYING_SIGNATURE:
            return "VERIFYING_SIGNATURE";
        case BOOT_IMAGE_AUTH_STATE_HASHING:
            return "HASHING";
        case BOOT_IMAGE_AUTH_STATE_AUTHENTIC:
            return "AUTHENTIC";
        case BOOT_IMAGE_AUTH_STATE_REJECTED:
            return "REJECTED";
        case BOOT_IMAGE_AUTH_STATE_FAILED:
            return "FAILED";
        default:
            return "UNKNOWN";
    }
}

const char *BootImageAuthenticator_ResultToString(
    BootImageAuthenticatorResult result
)
{
    switch (result)
    {
        case BOOT_IMAGE_AUTH_RESULT_NONE:
            return "NONE";
        case BOOT_IMAGE_AUTH_RESULT_READY:
            return "READY";
        case BOOT_IMAGE_AUTH_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";
        case BOOT_IMAGE_AUTH_RESULT_AUTHENTIC:
            return "AUTHENTIC";
        case BOOT_IMAGE_AUTH_RESULT_INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case BOOT_IMAGE_AUTH_RESULT_NO_TRUSTED_KEY:
            return "NO_TRUSTED_KEY";
        case BOOT_IMAGE_AUTH_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";
        case BOOT_IMAGE_AUTH_RESULT_NOT_READY:
            return "NOT_READY";
        case BOOT_IMAGE_AUTH_RESULT_BUSY:
            return "BUSY";
        case BOOT_IMAGE_AUTH_RESULT_UNSUPPORTED_ALGORITHM:
            return "UNSUPPORTED_ALGORITHM";
        case BOOT_IMAGE_AUTH_RESULT_UNKNOWN_KEY:
            return "UNKNOWN_KEY";
        case BOOT_IMAGE_AUTH_RESULT_TARGET_MISMATCH:
            return "TARGET_MISMATCH";
        case BOOT_IMAGE_AUTH_RESULT_LENGTH_REJECTED:
            return "LENGTH_REJECTED";
        case BOOT_IMAGE_AUTH_RESULT_SIGNATURE_INVALID:
            return "SIGNATURE_INVALID";
        case BOOT_IMAGE_AUTH_RESULT_SOURCE_FAILURE:
            return "SOURCE_FAILURE";
        case BOOT_IMAGE_AUTH_RESULT_CRC_MISMATCH:
            return "CRC_MISMATCH";
        case BOOT_IMAGE_AUTH_RESULT_SHA_MISMATCH:
            return "SHA_MISMATCH";
        case BOOT_IMAGE_AUTH_RESULT_INTERNAL_ERROR:
            return "INTERNAL_ERROR";
        default:
            return "UNKNOWN";
    }
}
