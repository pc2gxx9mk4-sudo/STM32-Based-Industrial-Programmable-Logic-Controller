/**
 * @file signed_image_verifier_host_test.c
 * @brief Exercises key policy, Ed25519, and bounded staged-image rescans.
 */

#include "signed_image_verifier.h"

#include "monocypher-ed25519.h"
#include "nor_flash_device.h"
#include "sha256.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static StagedImageStorageSnapshot storage_snapshot;
static StagedImageSlotInfo slot_information[STAGED_IMAGE_SLOT_COUNT];
static const uint8_t *host_image;
static size_t host_image_length;
static uint32_t host_read_count;
static uint32_t host_fail_read_number;
static size_t host_max_read_length;
static uint32_t assertion_count;
static uint32_t failure_count;

static uint8_t maximum_image[STAGED_IMAGE_MAX_LENGTH_BYTES];

#define EXPECT(condition) Expect((condition), #condition, __LINE__)

static void Expect(bool condition, const char *expression, int line)
{
    assertion_count++;
    if (!condition)
    {
        failure_count++;
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}
static uint8_t HexNibble(char value)
{
    if ((value >= '0') && (value <= '9'))
    {
        return (uint8_t)(value - '0');
    }
    if ((value >= 'a') && (value <= 'f'))
    {
        return (uint8_t)(10 + value - 'a');
    }
    return 0xFFU;
}

static bool DecodeHex(const char *source, uint8_t *destination, size_t length)
{
    if ((source == NULL) || (destination == NULL) ||
        (strlen(source) != length * 2U))
    {
        return false;
    }

    for (size_t index = 0U; index < length; index++)
    {
        const uint8_t high = HexNibble(source[index * 2U]);
        const uint8_t low = HexNibble(source[index * 2U + 1U]);
        if ((high > 0x0FU) || (low > 0x0FU))
        {
            return false;
        }
        destination[index] = (uint8_t)((high << 4U) | low);
    }
    return true;
}

static uint32_t ReadU32(const uint8_t *source)
{
    return (uint32_t)source[0] |
           ((uint32_t)source[1] << 8U) |
           ((uint32_t)source[2] << 16U) |
           ((uint32_t)source[3] << 24U);
}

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

static bool ParseDescriptor(
    const uint8_t descriptor[114],
    StagedImageManifest *manifest
)
{
    if ((descriptor == NULL) || (manifest == NULL))
    {
        return false;
    }
    memset(manifest, 0, sizeof(*manifest));
    manifest->signature_algorithm = descriptor[0];
    manifest->signing_key_id = descriptor[1];
    manifest->firmware_version = ReadU32(&descriptor[2]);
    manifest->target_id = ReadU32(&descriptor[6]);
    manifest->image_length = ReadU32(&descriptor[10]);
    manifest->image_crc32 = ReadU32(&descriptor[14]);
    memcpy(manifest->image_sha256, &descriptor[18], 32U);
    memcpy(manifest->signature, &descriptor[50], 64U);
    return true;
}

static void HostResetStorage(
    const StagedImageManifest *manifest,
    const uint8_t *image,
    size_t image_length
)
{
    memset(&storage_snapshot, 0, sizeof(storage_snapshot));
    memset(slot_information, 0, sizeof(slot_information));
    storage_snapshot.initialized = true;
    storage_snapshot.ready = true;
    storage_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
    storage_snapshot.target_slot = STAGED_IMAGE_SLOT_NONE;
    storage_snapshot.newest_slot = STAGED_IMAGE_SLOT_A;
    storage_snapshot.read_lease_slot = STAGED_IMAGE_SLOT_NONE;
    if (manifest != NULL)
    {
        slot_information[STAGED_IMAGE_SLOT_A].manifest_valid = true;
        slot_information[STAGED_IMAGE_SLOT_A].generation = 3U;
        slot_information[STAGED_IMAGE_SLOT_A].manifest = *manifest;
    }
    host_image = image;
    host_image_length = image_length;
    host_read_count = 0U;
    host_fail_read_number = 0U;
    host_max_read_length = 0U;
}

bool StagedImageStorage_GetSnapshot(StagedImageStorageSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = storage_snapshot;
    return true;
}

bool StagedImageStorage_GetSlot(
    StagedImageSlot slot,
    StagedImageSlotInfo *information
)
{
    if ((information == NULL) ||
        ((slot != STAGED_IMAGE_SLOT_A) &&
         (slot != STAGED_IMAGE_SLOT_B)))
    {
        return false;
    }
    *information = slot_information[slot];
    return true;
}

bool StagedImageStorage_AcquireReadLease(StagedImageSlot slot)
{
    if (!storage_snapshot.ready || storage_snapshot.read_lease_active ||
        (storage_snapshot.phase != STAGED_IMAGE_PHASE_IDLE) ||
        !slot_information[slot].manifest_valid)
    {
        return false;
    }
    storage_snapshot.read_lease_active = true;
    storage_snapshot.read_lease_slot = slot;
    return true;
}

bool StagedImageStorage_ReleaseReadLease(StagedImageSlot slot)
{
    if (!storage_snapshot.read_lease_active ||
        (storage_snapshot.read_lease_slot != slot))
    {
        return false;
    }
    storage_snapshot.read_lease_active = false;
    storage_snapshot.read_lease_slot = STAGED_IMAGE_SLOT_NONE;
    return true;
}

bool StagedImageStorage_IsReadLeaseHeld(StagedImageSlot slot)
{
    return storage_snapshot.read_lease_active &&
           (storage_snapshot.read_lease_slot == slot);
}

bool StagedImageStorage_GetLeasedImageRange(
    StagedImageSlot slot,
    uint32_t *address,
    uint32_t *length
)
{
    if ((address == NULL) || (length == NULL) ||
        !StagedImageStorage_IsReadLeaseHeld(slot) ||
        !slot_information[slot].manifest_valid)
    {
        return false;
    }
    *address = ((uint32_t)slot * STAGED_IMAGE_SLOT_SIZE_BYTES) +
               STAGED_IMAGE_DATA_OFFSET_BYTES;
    *length = slot_information[slot].manifest.image_length;
    return true;
}

const char *StagedImageStorage_SlotToString(StagedImageSlot slot)
{
    return (slot == STAGED_IMAGE_SLOT_A) ? "A" :
           ((slot == STAGED_IMAGE_SLOT_B) ? "B" : "NONE");
}

bool NorFlashDevice_Read(
    uint32_t address,
    uint8_t *data,
    size_t length
)
{
    host_read_count++;
    if (length > host_max_read_length)
    {
        host_max_read_length = length;
    }
    if ((data == NULL) || (length == 0U) ||
        (length > NOR_FLASH_DEVICE_PAGE_SIZE) ||
        (host_read_count == host_fail_read_number) ||
        (address < STAGED_IMAGE_DATA_OFFSET_BYTES))
    {
        return false;
    }

    const uint32_t offset = address - STAGED_IMAGE_DATA_OFFSET_BYTES;
    if ((host_image == NULL) ||
        (offset > host_image_length) ||
        (length > (host_image_length - offset)))
    {
        return false;
    }
    memcpy(data, &host_image[offset], length);
    return true;
}

static SignedImageTrustedKey BuildSignedManifest(
    StagedImageManifest *manifest,
    const uint8_t *image,
    size_t image_length,
    bool corrupt_crc,
    bool corrupt_sha
)
{
    SignedImageTrustedKey key;
    uint8_t seed[32];
    uint8_t secret_key[64];
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH];

    memset(manifest, 0, sizeof(*manifest));
    memset(&key, 0, sizeof(key));
    for (size_t index = 0U; index < sizeof(seed); index++)
    {
        seed[index] = (uint8_t)(0x31U + index);
    }
    key.algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
    key.key_id = 7U;
    crypto_ed25519_key_pair(secret_key, key.public_key, seed);

    manifest->signature_algorithm = key.algorithm;
    manifest->signing_key_id = key.key_id;
    manifest->firmware_version = 0x00010002UL;
    manifest->target_id = 1U;
    manifest->image_length = (uint32_t)image_length;
    manifest->image_crc32 = CalculateCrc32(image, image_length);
    EXPECT(Sha256_Compute(
        image,
        image_length,
        manifest->image_sha256));
    if (corrupt_crc)
    {
        manifest->image_crc32 ^= 1U;
    }
    if (corrupt_sha)
    {
        manifest->image_sha256[0] ^= 1U;
    }
    EXPECT(SignedImageVerifier_BuildMessage(manifest, message));
    crypto_ed25519_sign(
        manifest->signature,
        secret_key,
        message,
        sizeof(message));
    memset(secret_key, 0, sizeof(secret_key));
    memset(message, 0, sizeof(message));
    return key;
}

static SignedImageVerifierConfiguration ConfigurationFor(
    const SignedImageTrustedKey *key
)
{
    const SignedImageVerifierConfiguration configuration =
    {
        .trusted_keys = key,
        .trusted_key_count = (key == NULL) ? 0U : 1U,
        .expected_target_id = 1U
    };
    return configuration;
}

static SignedImageVerifierSnapshot Snapshot(void)
{
    SignedImageVerifierSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    EXPECT(SignedImageVerifier_GetSnapshot(&snapshot));
    return snapshot;
}

static SignedImageVerifierSnapshot RunToCompletion(uint32_t limit)
{
    SignedImageVerifierSnapshot snapshot = Snapshot();
    for (uint32_t iteration = 0U;
         (iteration < limit) &&
         ((snapshot.state == SIGNED_IMAGE_STATE_VERIFYING_SIGNATURE) ||
          (snapshot.state == SIGNED_IMAGE_STATE_HASHING));
         iteration++)
    {
        SignedImageVerifier_Process();
        snapshot = Snapshot();
    }
    return snapshot;
}

static void TestRfcAndOpenSslVectors(void)
{
    static const char rfc_public_hex[] =
        "d75a980182b10ab7d54bfed3c964073a"
        "0ee172f3daa62325af021a68f707511a";
    static const char rfc_signature_hex[] =
        "e5564300c360ac729086e2cc806e828a"
        "84877f1eb8e5d974d873e06522490155"
        "5fb8821590a33bacc61e39701cf9b46b"
        "d25bf5f0595bbe24655141438e7a100b";
    static const char openssl_public_hex[] =
        "4f008932f97d15da0345c8d82d096f3c"
        "890e66c4f2b75a84d84ec6ade31dc732";
    static const char descriptor_hex[] =
        "0107020001000100000022000000aa9379715672a51477a031a75b4458a5"
        "7612ec9f53fa8e99105becb1182ae65adc28c3f3c215574af98074192906"
        "3e96d3f4768a8f8cb913d8b8052786edcbdd97f52e19c1199406f5d44f4a"
        "fbe5a4b7f4a03bd93e7ebf505fa8763eb654451807faf000";
    uint8_t rfc_public[32];
    uint8_t rfc_signature[64];
    uint8_t descriptor[114];
    SignedImageTrustedKey key;
    StagedImageManifest manifest;
    uint8_t message[SIGNED_IMAGE_MESSAGE_LENGTH];

    EXPECT(DecodeHex(rfc_public_hex, rfc_public, sizeof(rfc_public)));
    EXPECT(DecodeHex(rfc_signature_hex, rfc_signature, sizeof(rfc_signature)));
    EXPECT(crypto_ed25519_check(
        rfc_signature,
        rfc_public,
        NULL,
        0U) == 0);
    rfc_signature[0] ^= 1U;
    EXPECT(crypto_ed25519_check(
        rfc_signature,
        rfc_public,
        NULL,
        0U) != 0);

    memset(&key, 0, sizeof(key));
    key.algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
    key.key_id = 7U;
    EXPECT(DecodeHex(openssl_public_hex, key.public_key, sizeof(key.public_key)));
    EXPECT(DecodeHex(descriptor_hex, descriptor, sizeof(descriptor)));
    EXPECT(ParseDescriptor(descriptor, &manifest));
    EXPECT(SignedImageVerifier_VerifyManifestSignature(&manifest, &key));
    EXPECT(SignedImageVerifier_BuildMessage(&manifest, message));
    EXPECT(memcmp(message, "ICUP-SIGN-V1\0\0\0\0", 16U) == 0);
    EXPECT(memcmp(&message[16], descriptor, 50U) == 0);
    manifest.signature[63] ^= 1U;
    EXPECT(!SignedImageVerifier_VerifyManifestSignature(&manifest, &key));
}

static void TestTrustConfiguration(void)
{
    SignedImageTrustedKey keys[5];
    SignedImageVerifierConfiguration configuration;
    SignedImageVerifierSnapshot snapshot;
    memset(keys, 0x5AU, sizeof(keys));
    for (size_t index = 0U; index < 5U; index++)
    {
        keys[index].algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
        keys[index].key_id = (uint8_t)(index + 1U);
    }

    configuration = ConfigurationFor(NULL);
    EXPECT(SignedImageVerifier_Init(&configuration));
    snapshot = Snapshot();
    EXPECT(snapshot.initialized);
    EXPECT(!snapshot.ready);
    EXPECT(snapshot.state == SIGNED_IMAGE_STATE_IDLE);
    EXPECT(snapshot.last_result == SIGNED_IMAGE_RESULT_NO_TRUSTED_KEY);
    EXPECT(!SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));

    configuration.expected_target_id = 0U;
    EXPECT(!SignedImageVerifier_Init(&configuration));
    EXPECT(Snapshot().state == SIGNED_IMAGE_STATE_DISABLED);

    configuration.expected_target_id = 1U;
    configuration.trusted_keys = keys;
    configuration.trusted_key_count = 5U;
    EXPECT(!SignedImageVerifier_Init(&configuration));

    configuration.trusted_key_count = 2U;
    keys[1].key_id = keys[0].key_id;
    EXPECT(!SignedImageVerifier_Init(&configuration));
    keys[1].key_id = 2U;
    keys[0].algorithm = 2U;
    EXPECT(!SignedImageVerifier_Init(&configuration));
    keys[0].algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
    keys[0].key_id = 0xFFU;
    EXPECT(!SignedImageVerifier_Init(&configuration));
    keys[0].key_id = 1U;
    memset(keys[0].public_key, 0, sizeof(keys[0].public_key));
    EXPECT(!SignedImageVerifier_Init(&configuration));
    memset(keys[0].public_key, 0xFF, sizeof(keys[0].public_key));
    EXPECT(!SignedImageVerifier_Init(&configuration));
}

static void TestSuccessfulAndMaximumScan(void)
{
    static const uint8_t short_image[] =
        "Industrial controller test image.\n";
    StagedImageManifest manifest;
    SignedImageTrustedKey key = BuildSignedManifest(
        &manifest,
        short_image,
        sizeof(short_image) - 1U,
        false,
        false);
    SignedImageVerifierConfiguration configuration = ConfigurationFor(&key);
    SignedImageVerifierSnapshot snapshot;

    HostResetStorage(&manifest, short_image, sizeof(short_image) - 1U);
    EXPECT(SignedImageVerifier_Init(&configuration));
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    EXPECT(host_read_count == 0U);
    SignedImageVerifier_Process();
    EXPECT(host_read_count == 0U);
    EXPECT(Snapshot().state == SIGNED_IMAGE_STATE_HASHING);
    snapshot = RunToCompletion(10U);
    EXPECT(snapshot.state == SIGNED_IMAGE_STATE_AUTHENTIC);
    EXPECT(snapshot.last_result == SIGNED_IMAGE_RESULT_AUTHENTIC);
    EXPECT(snapshot.signature_valid);
    EXPECT(snapshot.content_valid);
    EXPECT(snapshot.image_offset == sizeof(short_image) - 1U);
    EXPECT(snapshot.computed_crc32 == manifest.image_crc32);
    EXPECT(memcmp(
        snapshot.computed_sha256,
        manifest.image_sha256,
        sizeof(snapshot.computed_sha256)) == 0);
    EXPECT(!snapshot.read_lease_held);
    EXPECT(!storage_snapshot.read_lease_active);
    EXPECT(host_max_read_length <= NOR_FLASH_DEVICE_PAGE_SIZE);

    for (size_t index = 0U; index < sizeof(maximum_image); index++)
    {
        maximum_image[index] = (uint8_t)(index * 13U + 5U);
    }
    key = BuildSignedManifest(
        &manifest,
        maximum_image,
        sizeof(maximum_image),
        false,
        false);
    configuration = ConfigurationFor(&key);
    HostResetStorage(&manifest, maximum_image, sizeof(maximum_image));
    EXPECT(SignedImageVerifier_Init(&configuration));
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    snapshot = RunToCompletion(3000U);
    EXPECT(snapshot.state == SIGNED_IMAGE_STATE_AUTHENTIC);
    EXPECT(snapshot.image_offset == STAGED_IMAGE_MAX_LENGTH_BYTES);
    EXPECT(host_read_count ==
           (STAGED_IMAGE_MAX_LENGTH_BYTES / NOR_FLASH_DEVICE_PAGE_SIZE));
    EXPECT(host_max_read_length == NOR_FLASH_DEVICE_PAGE_SIZE);
}

static void TestPolicyAndSignatureRejection(void)
{
    static const uint8_t image[] = {1U, 2U, 3U, 4U};
    StagedImageManifest manifest;
    SignedImageTrustedKey key = BuildSignedManifest(
        &manifest, image, sizeof(image), false, false);
    SignedImageVerifierConfiguration configuration = ConfigurationFor(&key);

    HostResetStorage(&manifest, image, sizeof(image));
    EXPECT(SignedImageVerifier_Init(&configuration));
    slot_information[0].manifest.signature_algorithm = 2U;
    EXPECT(!SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    EXPECT(Snapshot().last_result ==
           SIGNED_IMAGE_RESULT_UNSUPPORTED_ALGORITHM);
    EXPECT(host_read_count == 0U);

    HostResetStorage(&manifest, image, sizeof(image));
    slot_information[0].manifest.signing_key_id = 8U;
    EXPECT(!SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    EXPECT(Snapshot().last_result == SIGNED_IMAGE_RESULT_UNKNOWN_KEY);
    EXPECT(host_read_count == 0U);

    HostResetStorage(&manifest, image, sizeof(image));
    slot_information[0].manifest.target_id = 2U;
    EXPECT(!SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    EXPECT(Snapshot().last_result == SIGNED_IMAGE_RESULT_TARGET_MISMATCH);
    EXPECT(host_read_count == 0U);

    HostResetStorage(&manifest, image, sizeof(image));
    slot_information[0].manifest.signature[0] ^= 1U;
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    SignedImageVerifier_Process();
    EXPECT(Snapshot().state == SIGNED_IMAGE_STATE_REJECTED);
    EXPECT(Snapshot().last_result == SIGNED_IMAGE_RESULT_SIGNATURE_INVALID);
    EXPECT(host_read_count == 0U);
    EXPECT(!storage_snapshot.read_lease_active);
}

static void TestContentAndMediaFailures(void)
{
    static const uint8_t image[300] = {1U, 2U, 3U};
    StagedImageManifest manifest;
    SignedImageTrustedKey key;
    SignedImageVerifierConfiguration configuration;
    SignedImageVerifierSnapshot snapshot;

    key = BuildSignedManifest(&manifest, image, sizeof(image), true, false);
    configuration = ConfigurationFor(&key);
    HostResetStorage(&manifest, image, sizeof(image));
    EXPECT(SignedImageVerifier_Init(&configuration));
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    snapshot = RunToCompletion(10U);
    EXPECT(snapshot.last_result == SIGNED_IMAGE_RESULT_CONTENT_CRC_MISMATCH);
    EXPECT(!snapshot.content_valid);

    key = BuildSignedManifest(&manifest, image, sizeof(image), false, true);
    configuration = ConfigurationFor(&key);
    HostResetStorage(&manifest, image, sizeof(image));
    EXPECT(SignedImageVerifier_Init(&configuration));
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    snapshot = RunToCompletion(10U);
    EXPECT(snapshot.last_result == SIGNED_IMAGE_RESULT_CONTENT_SHA_MISMATCH);

    key = BuildSignedManifest(&manifest, image, sizeof(image), false, false);
    configuration = ConfigurationFor(&key);
    HostResetStorage(&manifest, image, sizeof(image));
    host_fail_read_number = 2U;
    EXPECT(SignedImageVerifier_Init(&configuration));
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    snapshot = RunToCompletion(10U);
    EXPECT(snapshot.state == SIGNED_IMAGE_STATE_FAILED);
    EXPECT(snapshot.last_result == SIGNED_IMAGE_RESULT_MEDIA_FAILURE);
    EXPECT(!storage_snapshot.read_lease_active);

    HostResetStorage(&manifest, image, sizeof(image));
    EXPECT(SignedImageVerifier_Init(&configuration));
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    SignedImageVerifier_Process();
    storage_snapshot.ready = false;
    SignedImageVerifier_Process();
    snapshot = Snapshot();
    EXPECT(snapshot.state == SIGNED_IMAGE_STATE_FAILED);
    EXPECT(snapshot.last_result == SIGNED_IMAGE_RESULT_STORAGE_CHANGED);
    EXPECT(!storage_snapshot.read_lease_active);
}

static void TestCancelRestartCountersAndStrings(void)
{
    static const uint8_t image[512] = {9U};
    StagedImageManifest manifest;
    SignedImageTrustedKey key = BuildSignedManifest(
        &manifest, image, sizeof(image), false, false);
    SignedImageVerifierConfiguration configuration = ConfigurationFor(&key);
    SignedImageVerifierSnapshot snapshot;

    HostResetStorage(&manifest, image, sizeof(image));
    EXPECT(SignedImageVerifier_Init(&configuration));
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    EXPECT(!SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    EXPECT(SignedImageVerifier_Cancel());
    EXPECT(!SignedImageVerifier_Cancel());
    snapshot = Snapshot();
    EXPECT(snapshot.state == SIGNED_IMAGE_STATE_CANCELLED);
    EXPECT(!snapshot.signature_valid);
    EXPECT(!snapshot.content_valid);
    EXPECT(!storage_snapshot.read_lease_active);
    EXPECT(SignedImageVerifier_Start(STAGED_IMAGE_SLOT_A));
    snapshot = RunToCompletion(10U);
    EXPECT(snapshot.state == SIGNED_IMAGE_STATE_AUTHENTIC);

    for (uint8_t index = 0U; index < 8U; index++)
    {
        EXPECT(!SignedImageVerifier_Start(STAGED_IMAGE_SLOT_NONE));
    }
    snapshot = Snapshot();
    EXPECT(snapshot.start_requests == 3U);
    EXPECT(snapshot.policy_rejections == 3U);
    EXPECT(strcmp(
        SignedImageVerifier_StateToString(SIGNED_IMAGE_STATE_HASHING),
        "HASHING") == 0);
    EXPECT(strcmp(
        SignedImageVerifier_ResultToString(
            SIGNED_IMAGE_RESULT_SIGNATURE_INVALID),
        "SIGNATURE_INVALID") == 0);
    EXPECT(strcmp(
        SignedImageVerifier_ResultToString((SignedImageVerifierResult)99),
        "NONE") == 0);
    EXPECT(!SignedImageVerifier_GetSnapshot(NULL));
}

int main(void)
{
    TestRfcAndOpenSslVectors();
    TestTrustConfiguration();
    TestSuccessfulAndMaximumScan();
    TestPolicyAndSignatureRejection();
    TestContentAndMediaFailures();
    TestCancelRestartCountersAndStrings();

    if (failure_count != 0U)
    {
        (void)printf(
            "Signed image verifier host tests: FAIL "
            "assertions=%lu failures=%lu\n",
            (unsigned long)assertion_count,
            (unsigned long)failure_count
        );
        return 1;
    }

    (void)printf(
        "Signed image verifier host tests: PASS assertions=%lu\n",
        (unsigned long)assertion_count
    );
    return 0;
}
