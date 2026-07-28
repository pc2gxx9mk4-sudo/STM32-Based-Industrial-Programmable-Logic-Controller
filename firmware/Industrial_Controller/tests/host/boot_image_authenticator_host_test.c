/**
 * @file boot_image_authenticator_host_test.c
 * @brief Exercises source-independent signature-first boot authentication.
 */

#include "boot_image_authenticator.h"

#include "monocypher-ed25519.h"
#include "sha256.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t test_image[BOOT_IMAGE_MAX_LENGTH_BYTES];
static uint8_t test_secret_key[64];
static SignedImageTrustedKey test_key;
static size_t source_length;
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

static void WriteU32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U);
    data[3] = (uint8_t)(value >> 24U);
}

static void BuildCanonicalMessage(
    const StagedImageManifest *manifest,
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH]
)
{
    static const uint8_t domain[16] =
    {
        'I', 'C', 'U', 'P', '-', 'S', 'I', 'G',
        'N', '-', 'V', '1', 0U, 0U, 0U, 0U
    };
    memcpy(message, domain, sizeof(domain));
    message[16] = manifest->signature_algorithm;
    message[17] = manifest->signing_key_id;
    WriteU32(&message[18], manifest->firmware_version);
    WriteU32(&message[22], manifest->target_id);
    WriteU32(&message[26], manifest->image_length);
    WriteU32(&message[30], manifest->image_crc32);
    memcpy(&message[34], manifest->image_sha256, 32U);
}

static void InitializeKey(void)
{
    uint8_t seed[32];
    memset(&test_key, 0, sizeof(test_key));
    for (size_t index = 0U; index < sizeof(seed); index++)
    {
        seed[index] = (uint8_t)(0x61U + index);
    }
    test_key.algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
    test_key.key_id = 9U;
    crypto_ed25519_key_pair(test_secret_key, test_key.public_key, seed);
    memset(seed, 0, sizeof(seed));
}

static StagedImageManifest SignedManifest(size_t length)
{
    StagedImageManifest manifest;
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH];
    memset(&manifest, 0, sizeof(manifest));
    for (size_t index = 0U; index < length; index++)
    {
        test_image[index] = (uint8_t)(0xA7U ^ (uint8_t)(index * 13U));
    }
    manifest.signature_algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
    manifest.signing_key_id = test_key.key_id;
    manifest.firmware_version = 12U;
    manifest.target_id = 1U;
    manifest.image_length = (uint32_t)length;
    manifest.image_crc32 = CalculateCrc32(test_image, length);
    if (!Sha256_Compute(test_image, length, manifest.image_sha256))
    {
        (void)fprintf(stderr, "SHA fixture failure\n");
    }
    BuildCanonicalMessage(&manifest, message);
    crypto_ed25519_sign(
        manifest.signature,
        test_secret_key,
        message,
        sizeof(message));
    memset(message, 0, sizeof(message));
    source_length = length;
    source_reads = 0U;
    fail_source_read = 0U;
    maximum_source_read = 0U;
    return manifest;
}

static bool ReadImage(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
)
{
    const uintptr_t source_tag = (uintptr_t)context;
    source_reads++;
    if (length > maximum_source_read)
    {
        maximum_source_read = length;
    }
    if ((source_tag < 1U) || (source_tag > 3U) ||
        (source_reads == fail_source_read) || (data == NULL) ||
        (length == 0U) || (length > BOOT_IMAGE_AUTHENTICATOR_CHUNK_SIZE) ||
        (offset > source_length) ||
        (length > source_length - (size_t)offset))
    {
        return false;
    }
    memcpy(data, &test_image[offset], length);
    return true;
}

static SignedImageVerifierConfiguration Configuration(void)
{
    const SignedImageVerifierConfiguration configuration =
    {
        .trusted_keys = &test_key,
        .trusted_key_count = 1U,
        .expected_target_id = 1U
    };
    return configuration;
}

static BootImageAuthenticatorSnapshot Snapshot(void)
{
    BootImageAuthenticatorSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    if (!BootImageAuthenticator_GetSnapshot(&snapshot))
    {
        (void)fprintf(stderr, "Snapshot failure\n");
    }
    return snapshot;
}

static BootImageAuthenticatorSnapshot Run(uint32_t limit)
{
    BootImageAuthenticatorSnapshot snapshot = Snapshot();
    for (uint32_t iteration = 0U;
         (iteration < limit) &&
         ((snapshot.state == BOOT_IMAGE_AUTH_STATE_VERIFYING_SIGNATURE) ||
          (snapshot.state == BOOT_IMAGE_AUTH_STATE_HASHING));
         iteration++)
    {
        BootImageAuthenticator_Process();
        snapshot = Snapshot();
    }
    return snapshot;
}

static bool IdentityMatches(
    const BootImageIdentity *identity,
    const StagedImageManifest *manifest
)
{
    return (identity->product_id == manifest->target_id) &&
           (identity->release_counter == manifest->firmware_version) &&
           (identity->image_length == manifest->image_length) &&
           (identity->image_crc32 == manifest->image_crc32) &&
           (memcmp(identity->image_sha256,
                   manifest->image_sha256,
                   sizeof(identity->image_sha256)) == 0);
}

static bool TestConfigurationPolicy(void)
{
    SignedImageVerifierConfiguration configuration = Configuration();
    EXPECT(BootImageAuthenticator_Init(&configuration));
    EXPECT(Snapshot().ready);

    configuration.trusted_key_count = 0U;
    configuration.trusted_keys = NULL;
    EXPECT(BootImageAuthenticator_Init(&configuration));
    EXPECT(!Snapshot().ready);
    EXPECT(Snapshot().last_result == BOOT_IMAGE_AUTH_RESULT_NO_TRUSTED_KEY);

    configuration = Configuration();
    configuration.expected_target_id = 0U;
    EXPECT(!BootImageAuthenticator_Init(&configuration));
    EXPECT(Snapshot().last_result ==
           BOOT_IMAGE_AUTH_RESULT_INVALID_CONFIGURATION);

    SignedImageTrustedKey invalid_key = test_key;
    memset(invalid_key.public_key, 0, sizeof(invalid_key.public_key));
    configuration = Configuration();
    configuration.trusted_keys = &invalid_key;
    EXPECT(!BootImageAuthenticator_Init(&configuration));
    return true;
}

static bool TestValidSourcesAndBoundaries(void)
{
    const size_t lengths[] =
    {
        BOOT_IMAGE_MIN_LENGTH_BYTES,
        257U,
        BOOT_IMAGE_MAX_LENGTH_BYTES
    };
    const SignedImageVerifierConfiguration configuration = Configuration();

    for (size_t test = 0U; test < sizeof(lengths) / sizeof(lengths[0]); test++)
    {
        const StagedImageManifest manifest = SignedManifest(lengths[test]);
        const BootImageAuthenticatorSource source =
        {
            .read = ReadImage,
            .context = (void *)(uintptr_t)(test + 1U)
        };
        BootImageIdentity identity;
        memset(&identity, 0xA5, sizeof(identity));

        EXPECT(BootImageAuthenticator_Init(&configuration));
        EXPECT(BootImageAuthenticator_Start(
            &manifest,
            UINT32_MAX - (uint32_t)test,
            &source));
        EXPECT(source_reads == 0U);
        EXPECT(!BootImageAuthenticator_GetIdentity(&identity));
        for (size_t index = 0U; index < sizeof(identity); index++)
        {
            EXPECT(((const uint8_t *)&identity)[index] == 0xA5U);
        }
        BootImageAuthenticator_Process();
        EXPECT(source_reads == 0U);
        EXPECT(Snapshot().signature_valid);
        EXPECT(!BootImageAuthenticator_Start(
            &manifest,
            1U,
            &source));
        EXPECT(Snapshot().last_result == BOOT_IMAGE_AUTH_RESULT_BUSY);

        const BootImageAuthenticatorSnapshot snapshot = Run(2000U);
        EXPECT(snapshot.state == BOOT_IMAGE_AUTH_STATE_AUTHENTIC);
        EXPECT(snapshot.last_result == BOOT_IMAGE_AUTH_RESULT_AUTHENTIC);
        EXPECT(snapshot.bytes_hashed == lengths[test]);
        EXPECT(maximum_source_read <= BOOT_IMAGE_AUTHENTICATOR_CHUNK_SIZE);
        EXPECT(BootImageAuthenticator_GetIdentity(&identity));
        EXPECT(IdentityMatches(&identity, &manifest));
    }
    return true;
}

static bool ExpectStartRejection(
    StagedImageManifest *manifest,
    BootImageAuthenticatorResult result
)
{
    const SignedImageVerifierConfiguration configuration = Configuration();
    const BootImageAuthenticatorSource source =
    {
        .read = ReadImage,
        .context = (void *)(uintptr_t)1U
    };
    EXPECT(BootImageAuthenticator_Init(&configuration));
    EXPECT(!BootImageAuthenticator_Start(manifest, 1U, &source));
    EXPECT(Snapshot().last_result == result);
    EXPECT(source_reads == 0U);
    return true;
}

static bool TestPolicyAndContentFailures(void)
{
    StagedImageManifest manifest = SignedManifest(300U);
    StagedImageManifest changed = manifest;
    changed.signature_algorithm = 2U;
    EXPECT(ExpectStartRejection(
        &changed,
        BOOT_IMAGE_AUTH_RESULT_UNSUPPORTED_ALGORITHM));

    changed = manifest;
    changed.signing_key_id++;
    EXPECT(ExpectStartRejection(&changed, BOOT_IMAGE_AUTH_RESULT_UNKNOWN_KEY));
    changed = manifest;
    changed.target_id++;
    EXPECT(ExpectStartRejection(
        &changed,
        BOOT_IMAGE_AUTH_RESULT_TARGET_MISMATCH));
    changed = manifest;
    changed.image_length = BOOT_IMAGE_MIN_LENGTH_BYTES - 1U;
    EXPECT(ExpectStartRejection(
        &changed,
        BOOT_IMAGE_AUTH_RESULT_LENGTH_REJECTED));

    const SignedImageVerifierConfiguration configuration = Configuration();
    const BootImageAuthenticatorSource source =
    {
        .read = ReadImage,
        .context = (void *)(uintptr_t)1U
    };
    BootImageIdentity sentinel;
    memset(&sentinel, 0x3C, sizeof(sentinel));

    changed = manifest;
    changed.signature[0] ^= 1U;
    EXPECT(BootImageAuthenticator_Init(&configuration));
    EXPECT(BootImageAuthenticator_Start(&changed, 1U, &source));
    BootImageAuthenticator_Process();
    EXPECT(Snapshot().last_result ==
           BOOT_IMAGE_AUTH_RESULT_SIGNATURE_INVALID);
    EXPECT(source_reads == 0U);
    EXPECT(!BootImageAuthenticator_GetIdentity(&sentinel));

    manifest = SignedManifest(300U);
    EXPECT(BootImageAuthenticator_Init(&configuration));
    fail_source_read = 1U;
    EXPECT(BootImageAuthenticator_Start(&manifest, 1U, &source));
    EXPECT(Run(4U).last_result == BOOT_IMAGE_AUTH_RESULT_SOURCE_FAILURE);

    changed = SignedManifest(300U);
    changed.image_crc32 ^= 1U;
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH];
    BuildCanonicalMessage(&changed, message);
    crypto_ed25519_sign(changed.signature,
                        test_secret_key,
                        message,
                        sizeof(message));
    EXPECT(BootImageAuthenticator_Init(&configuration));
    EXPECT(BootImageAuthenticator_Start(&changed, 1U, &source));
    EXPECT(Run(8U).last_result == BOOT_IMAGE_AUTH_RESULT_CRC_MISMATCH);

    changed = SignedManifest(300U);
    changed.image_sha256[0] ^= 1U;
    BuildCanonicalMessage(&changed, message);
    crypto_ed25519_sign(changed.signature,
                        test_secret_key,
                        message,
                        sizeof(message));
    EXPECT(BootImageAuthenticator_Init(&configuration));
    EXPECT(BootImageAuthenticator_Start(&changed, 1U, &source));
    EXPECT(Run(8U).last_result == BOOT_IMAGE_AUTH_RESULT_SHA_MISMATCH);
    memset(message, 0, sizeof(message));
    return true;
}

int main(void)
{
    InitializeKey();
    if (!TestConfigurationPolicy() ||
        !TestValidSourcesAndBoundaries() ||
        !TestPolicyAndContentFailures())
    {
        return 1;
    }
    memset(test_secret_key, 0, sizeof(test_secret_key));
    (void)printf("PASS boot_image_authenticator assertions=%lu\n",
                 (unsigned long)assertion_count);
    return 0;
}
