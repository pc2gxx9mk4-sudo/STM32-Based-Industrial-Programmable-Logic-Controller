/**
 * @file boot_metadata_store_host_test.c
 * @brief Exercises boot-journal recovery and exhaustive write interruption.
 */

#include "boot_metadata_store.h"

#include "boot_policy.h"
#include "fram_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_FRAM_SIZE FRAM_DEVICE_CAPACITY_BYTES
#define HOST_BODY_LENGTH 124U
#define HOST_CRC_INPUT_LENGTH 120U
#define HOST_CRC_OFFSET 120U
#define HOST_COMMIT_OFFSET 124U

static uint8_t host_media[HOST_FRAM_SIZE];
static bool host_fram_ready;
static uint32_t host_read_calls;
static uint32_t host_write_calls;
static uint32_t host_fail_read_call;
static uint32_t host_fail_write_call;
static uint32_t host_corrupt_read_call;
static size_t host_partial_write_length;
static bool host_out_of_region_access;
static uint32_t assertion_count;

#define HOST_EXPECT(condition)                                           \
    do                                                                   \
    {                                                                    \
        assertion_count++;                                               \
        if (!(condition))                                                \
        {                                                                \
            fprintf(stderr,                                              \
                    "Assertion failed at %s:%d: %s\n",                  \
                    __FILE__,                                            \
                    __LINE__,                                            \
                    #condition);                                         \
            return false;                                                \
        }                                                                \
    } while (0)

bool FramDevice_GetSnapshot(FramDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->initialized = true;
    snapshot->ready = host_fram_ready;
    return true;
}

bool FramDevice_Read(
    uint16_t address,
    uint8_t *data,
    size_t length
)
{
    host_read_calls++;
    if ((data == NULL) || (length == 0U) ||
        ((size_t)address + length > sizeof(host_media)))
    {
        return false;
    }
    if ((address < BOOT_METADATA_STORE_BASE_ADDRESS) ||
        ((size_t)address + length >
         BOOT_METADATA_STORE_BASE_ADDRESS +
         (BOOT_METADATA_STORE_RECORD_COUNT *
          BOOT_METADATA_STORE_RECORD_LENGTH)))
    {
        host_out_of_region_access = true;
    }
    if (!host_fram_ready ||
        ((host_fail_read_call != 0U) &&
         (host_read_calls == host_fail_read_call)))
    {
        return false;
    }

    memcpy(data, &host_media[address], length);
    if ((host_corrupt_read_call != 0U) &&
        (host_read_calls == host_corrupt_read_call))
    {
        data[length - 1U] ^= 0x01U;
    }
    return true;
}

bool FramDevice_Write(
    uint16_t address,
    const uint8_t *data,
    size_t length
)
{
    host_write_calls++;
    if ((data == NULL) || (length == 0U) ||
        ((size_t)address + length > sizeof(host_media)))
    {
        return false;
    }
    if ((address < BOOT_METADATA_STORE_BASE_ADDRESS) ||
        ((size_t)address + length >
         BOOT_METADATA_STORE_BASE_ADDRESS +
         (BOOT_METADATA_STORE_RECORD_COUNT *
          BOOT_METADATA_STORE_RECORD_LENGTH)))
    {
        host_out_of_region_access = true;
    }
    if (!host_fram_ready)
    {
        return false;
    }

    if ((host_fail_write_call != 0U) &&
        (host_write_calls == host_fail_write_call))
    {
        const size_t partial =
            (host_partial_write_length > length) ?
                length : host_partial_write_length;
        if (partial != 0U)
        {
            memcpy(&host_media[address], data, partial);
        }
        return false;
    }

    memcpy(&host_media[address], data, length);
    return true;
}

static void HostReset(bool ready)
{
    memset(host_media, 0xFF, sizeof(host_media));
    host_fram_ready = ready;
    host_read_calls = 0U;
    host_write_calls = 0U;
    host_fail_read_call = 0U;
    host_fail_write_call = 0U;
    host_corrupt_read_call = 0U;
    host_partial_write_length = 0U;
    host_out_of_region_access = false;
}

static uint16_t HostReadU16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] |
           ((uint16_t)bytes[1] << 8U);
}

static uint32_t HostReadU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void HostWriteU32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static uint32_t HostCrc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;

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
    return crc ^ 0xFFFFFFFFUL;
}

static void HostRepairRecordCrc(uint8_t *record)
{
    HostWriteU32(&record[HOST_CRC_OFFSET],
                 HostCrc32(record, HOST_CRC_INPUT_LENGTH));
}

static BootImageIdentity HostIdentity(
    uint32_t version,
    uint32_t length,
    uint8_t seed
)
{
    BootImageIdentity identity;
    memset(&identity, 0, sizeof(identity));
    identity.product_id = 1U;
    identity.release_counter = version;
    identity.image_length = length;
    identity.image_crc32 = 0xA5A50000UL ^ version ^ length;
    for (size_t index = 0U;
         index < BOOT_IMAGE_SHA256_LENGTH;
         index++)
    {
        identity.image_sha256[index] =
            (uint8_t)(seed + (uint8_t)index);
    }
    return identity;
}

static bool HostFactoryMetadata(
    uint32_t version,
    BootMetadata *metadata
)
{
    const BootImageIdentity identity =
        HostIdentity(version, 160000U, (uint8_t)(0x10U + version));
    return BootPolicy_CreateFactoryConfirmed(&identity, metadata) ==
           BOOT_POLICY_RESULT_SUCCESS;
}

static uint8_t *HostRecord(uint8_t index)
{
    return &host_media[
        BOOT_METADATA_STORE_BASE_ADDRESS +
        ((size_t)index * BOOT_METADATA_STORE_RECORD_LENGTH)
    ];
}

static bool HostMetadataEqual(
    const BootMetadata *left,
    const BootMetadata *right
)
{
    const bool candidates_equal =
        BootPolicy_ImageIdentityIsEqual(
            &left->candidate_image,
            &right->candidate_image) ||
        ((left->candidate_image.product_id == 0U) &&
         (right->candidate_image.product_id == 0U) &&
         (memcmp(&left->candidate_image,
                 &right->candidate_image,
                 sizeof(left->candidate_image)) == 0));
    return (left->state == right->state) &&
           (left->trial_attempts == right->trial_attempts) &&
           (left->recovery_available == right->recovery_available) &&
           (left->candidate_slot == right->candidate_slot) &&
           (left->active_release_counter ==
            right->active_release_counter) &&
           (left->candidate_generation == right->candidate_generation) &&
           BootPolicy_ImageIdentityIsEqual(
               &left->confirmed_image,
               &right->confirmed_image) &&
           candidates_equal;
}

static bool HostLoadEquals(const BootMetadata *expected)
{
    BootMetadata loaded;
    memset(&loaded, 0xA5, sizeof(loaded));
    uint32_t generation = UINT32_MAX;
    HOST_EXPECT(
        BootMetadataStore_Load(&loaded, &generation) ==
        BOOT_METADATA_STORE_RESULT_LOADED
    );
    HOST_EXPECT(HostMetadataEqual(&loaded, expected));
    return true;
}

static bool HostTestAbsentAndEmptyMedia(void)
{
    HostReset(false);
    HOST_EXPECT(!BootMetadataStore_Init());
    BootMetadataStoreSnapshot snapshot;
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                BOOT_METADATA_STORE_RESULT_NOT_READY);
    HOST_EXPECT(snapshot.read_operations == 0U);
    HOST_EXPECT(snapshot.write_operations == 0U);

    HostReset(true);
    HOST_EXPECT(BootMetadataStore_Init());
    HOST_EXPECT(host_read_calls == BOOT_METADATA_STORE_RECORD_COUNT);
    HOST_EXPECT(host_write_calls == 0U);
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(!snapshot.has_record);
    HOST_EXPECT(snapshot.empty_records ==
                BOOT_METADATA_STORE_RECORD_COUNT);
    HOST_EXPECT(snapshot.last_result ==
                BOOT_METADATA_STORE_RESULT_NOT_FOUND);
    HOST_EXPECT(snapshot.bytes_read ==
                BOOT_METADATA_STORE_RECORD_COUNT *
                BOOT_METADATA_STORE_RECORD_LENGTH);

    BootMetadata sentinel;
    memset(&sentinel, 0x5A, sizeof(sentinel));
    BootMetadata output = sentinel;
    uint32_t generation = 0xA5A5A5A5UL;
    HOST_EXPECT(
        BootMetadataStore_Load(&output, &generation) ==
        BOOT_METADATA_STORE_RESULT_NOT_FOUND
    );
    HOST_EXPECT(memcmp(&output, &sentinel, sizeof(output)) == 0);
    HOST_EXPECT(generation == 0xA5A5A5A5UL);
    return true;
}

static bool HostTestExactRecordAndRotation(void)
{
    HostReset(true);
    HOST_EXPECT(BootMetadataStore_Init());
    BootMetadata factory;
    HOST_EXPECT(HostFactoryMetadata(1U, &factory));
    HOST_EXPECT(
        BootMetadataStore_Store(&factory) ==
        BOOT_METADATA_STORE_RESULT_STORED
    );

    const uint8_t *record = HostRecord(0U);
    HOST_EXPECT(memcmp(record, "BMT1", 4U) == 0);
    HOST_EXPECT(HostReadU16(&record[4]) == 1U);
    HOST_EXPECT(HostReadU16(&record[6]) == 128U);
    HOST_EXPECT(HostReadU32(&record[8]) == 1U);
    HOST_EXPECT(record[12] == BOOT_METADATA_STATE_CONFIRMED);
    HOST_EXPECT(record[13] == 0U);
    HOST_EXPECT(record[14] == BOOT_POLICY_TRIAL_ATTEMPT_LIMIT);
    HOST_EXPECT(record[15] == 0U);
    HOST_EXPECT(record[16] == BOOT_CANDIDATE_SLOT_NONE);
    HOST_EXPECT(record[17] == 0U && record[18] == 0U && record[19] == 0U);
    HOST_EXPECT(HostReadU32(&record[20]) == 1U);
    HOST_EXPECT(HostReadU32(&record[24]) == 1U);
    HOST_EXPECT(HostReadU32(&record[28]) == 1U);
    HOST_EXPECT(HostReadU32(&record[32]) == 0U);
    HOST_EXPECT(HostReadU32(&record[36]) == 0U);
    HOST_EXPECT(HostReadU32(&record[40]) ==
                factory.confirmed_image.image_length);
    HOST_EXPECT(HostReadU32(&record[44]) ==
                factory.confirmed_image.image_crc32);
    HOST_EXPECT(memcmp(&record[48],
                       factory.confirmed_image.image_sha256,
                       BOOT_IMAGE_SHA256_LENGTH) == 0);
    HOST_EXPECT(HostReadU32(&record[120]) ==
                HostCrc32(record, HOST_CRC_INPUT_LENGTH));
    HOST_EXPECT(memcmp(&record[124], "CMIT", 4U) == 0);
    HOST_EXPECT(!host_out_of_region_access);
    HOST_EXPECT(HostLoadEquals(&factory));

    BootMetadataStoreSnapshot snapshot;
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.write_operations == 3U);
    HOST_EXPECT(snapshot.bytes_written == 132U);
    HOST_EXPECT(snapshot.read_operations == 10U);
    HOST_EXPECT(snapshot.bytes_read == 1152U);

    BootImageIdentity candidate = HostIdentity(2U, 170000U, 0x50U);
    BootMetadata pending;
    HOST_EXPECT(
        BootPolicy_RequestInstall(
            &factory,
            &candidate,
            BOOT_CANDIDATE_SLOT_B,
            UINT32_MAX,
            &pending) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(
        BootMetadataStore_Store(&pending) ==
        BOOT_METADATA_STORE_RESULT_STORED
    );
    HOST_EXPECT(HostReadU32(&HostRecord(1U)[8]) == 2U);
    HOST_EXPECT(HostRecord(1U)[12] ==
                BOOT_METADATA_STATE_INSTALL_PENDING);
    HOST_EXPECT(HostRecord(1U)[16] == BOOT_CANDIDATE_SLOT_B);
    HOST_EXPECT(HostLoadEquals(&pending));
    return true;
}

static bool HostCreateEncodedFactory(uint8_t record[128])
{
    HostReset(true);
    if (!BootMetadataStore_Init())
    {
        return false;
    }
    BootMetadata factory;
    if (!HostFactoryMetadata(1U, &factory) ||
        (BootMetadataStore_Store(&factory) !=
         BOOT_METADATA_STORE_RESULT_STORED))
    {
        return false;
    }
    memcpy(record, HostRecord(0U), 128U);
    return true;
}

static bool HostTestCorruptionClasses(void)
{
    uint8_t original[128];
    HOST_EXPECT(HostCreateEncodedFactory(original));

    uint8_t record[128];
    BootMetadataStoreSnapshot snapshot;

    memcpy(record, original, sizeof(record));
    record[0] ^= 1U;
    HostReset(true);
    memcpy(HostRecord(0U), record, sizeof(record));
    HOST_EXPECT(!BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.format_failures == 1U);
    HOST_EXPECT(snapshot.last_result == BOOT_METADATA_STORE_RESULT_CORRUPT);

    const size_t format_offsets[] = {4U, 6U, 14U, 15U, 17U};
    for (size_t index = 0U;
        index < sizeof(format_offsets) / sizeof(format_offsets[0]);
         index++)
    {
        memcpy(record, original, sizeof(record));
        const uint8_t corruption =
            (format_offsets[index] == 15U) ? 0x02U : 0x01U;
        record[format_offsets[index]] ^= corruption;
        HostReset(true);
        memcpy(HostRecord(0U), record, sizeof(record));
        HOST_EXPECT(!BootMetadataStore_Init());
        HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
        HOST_EXPECT(snapshot.format_failures == 1U);
        HOST_EXPECT(snapshot.last_result ==
                    BOOT_METADATA_STORE_RESULT_CORRUPT);
    }

    memcpy(record, original, sizeof(record));
    record[12] = 0U;
    HostRepairRecordCrc(record);
    HostReset(true);
    memcpy(HostRecord(0U), record, sizeof(record));
    HOST_EXPECT(!BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.semantic_failures == 1U);

    memcpy(record, original, sizeof(record));
    record[HOST_CRC_OFFSET] ^= 1U;
    HostReset(true);
    memcpy(HostRecord(0U), record, sizeof(record));
    HOST_EXPECT(!BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.crc_failures == 1U);

    memcpy(record, original, sizeof(record));
    record[HOST_COMMIT_OFFSET] ^= 1U;
    HostReset(true);
    memcpy(HostRecord(0U), record, sizeof(record));
    HOST_EXPECT(!BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.uncommitted_records == 1U);

    HostReset(true);
    memcpy(HostRecord(0U), original, sizeof(original));
    memcpy(HostRecord(1U), record, sizeof(record));
    HOST_EXPECT(BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.has_record);
    HOST_EXPECT(snapshot.recovered);
    HOST_EXPECT(snapshot.valid_records == 1U);
    HOST_EXPECT(snapshot.uncommitted_records == 1U);
    return true;
}

static bool HostTestGenerationSelection(void)
{
    uint8_t original[128];
    HOST_EXPECT(HostCreateEncodedFactory(original));
    BootMetadataStoreSnapshot snapshot;

    HostReset(true);
    memcpy(HostRecord(0U), original, 128U);
    memcpy(HostRecord(1U), original, 128U);
    HOST_EXPECT(BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.active_record_index == 0U);
    HOST_EXPECT(snapshot.active_generation == 1U);

    uint8_t different[128];
    memcpy(different, original, sizeof(different));
    HostWriteU32(&different[44], HostReadU32(&different[44]) ^ 1U);
    HostRepairRecordCrc(different);
    HostReset(true);
    memcpy(HostRecord(0U), original, 128U);
    memcpy(HostRecord(1U), different, 128U);
    HOST_EXPECT(!BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.generation_conflict);
    HOST_EXPECT(snapshot.last_result == BOOT_METADATA_STORE_RESULT_CONFLICT);

    uint8_t half_range[128];
    memcpy(half_range, original, sizeof(half_range));
    HostWriteU32(&half_range[8], 0x80000001UL);
    HostRepairRecordCrc(half_range);
    HostReset(true);
    memcpy(HostRecord(0U), original, 128U);
    memcpy(HostRecord(1U), half_range, 128U);
    HOST_EXPECT(!BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.generation_conflict);

    uint8_t before_wrap[128];
    uint8_t after_wrap[128];
    memcpy(before_wrap, original, sizeof(before_wrap));
    memcpy(after_wrap, original, sizeof(after_wrap));
    HostWriteU32(&before_wrap[8], UINT32_MAX);
    HostWriteU32(&after_wrap[8], 0U);
    HostRepairRecordCrc(before_wrap);
    HostRepairRecordCrc(after_wrap);
    HostReset(true);
    memcpy(HostRecord(0U), before_wrap, 128U);
    memcpy(HostRecord(1U), after_wrap, 128U);
    HOST_EXPECT(BootMetadataStore_Init());
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.active_record_index == 1U);
    HOST_EXPECT(snapshot.active_generation == 0U);
    return true;
}

static bool HostBuildInterruptionBaseline(
    uint8_t baseline_media[HOST_FRAM_SIZE],
    BootMetadata *factory,
    BootMetadata *pending
)
{
    HostReset(true);
    if (!BootMetadataStore_Init() ||
        !HostFactoryMetadata(1U, factory) ||
        (BootMetadataStore_Store(factory) !=
         BOOT_METADATA_STORE_RESULT_STORED))
    {
        return false;
    }
    memcpy(HostRecord(1U), HostRecord(0U), 128U);
    const BootImageIdentity candidate =
        HostIdentity(2U, 170000U, 0x60U);
    if (BootPolicy_RequestInstall(
            factory,
            &candidate,
            BOOT_CANDIDATE_SLOT_A,
            7U,
            pending) != BOOT_POLICY_RESULT_SUCCESS)
    {
        return false;
    }
    memcpy(baseline_media, host_media, HOST_FRAM_SIZE);
    return true;
}

static bool HostTestEveryWritePrefix(void)
{
    static uint8_t baseline_media[HOST_FRAM_SIZE];
    BootMetadata factory;
    BootMetadata pending;
    HOST_EXPECT(HostBuildInterruptionBaseline(
        baseline_media,
        &factory,
        &pending));

    const size_t write_lengths[] = {4U, HOST_BODY_LENGTH, 4U};
    for (uint32_t write_call = 1U; write_call <= 3U; write_call++)
    {
        const size_t length = write_lengths[write_call - 1U];
        for (size_t prefix = 0U; prefix <= length; prefix++)
        {
            memcpy(host_media, baseline_media, sizeof(host_media));
            host_fram_ready = true;
            host_read_calls = 0U;
            host_write_calls = 0U;
            host_fail_read_call = 0U;
            host_fail_write_call = 0U;
            host_corrupt_read_call = 0U;
            host_partial_write_length = 0U;
            host_out_of_region_access = false;
            HOST_EXPECT(BootMetadataStore_Init());

            host_fail_write_call = write_call;
            host_partial_write_length = prefix;
            HOST_EXPECT(
                BootMetadataStore_Store(&pending) ==
                BOOT_METADATA_STORE_RESULT_IO_ERROR
            );
            HOST_EXPECT(HostLoadEquals(&factory));

            host_fail_write_call = 0U;
            host_partial_write_length = 0U;
            HOST_EXPECT(BootMetadataStore_Init());
            if ((write_call == 3U) && (prefix == length))
            {
                HOST_EXPECT(HostLoadEquals(&pending));
            }
            else
            {
                HOST_EXPECT(HostLoadEquals(&factory));
            }
            HOST_EXPECT(!host_out_of_region_access);
        }
    }
    return true;
}

static bool HostTestIoAndVerificationFailures(void)
{
    uint8_t baseline[HOST_FRAM_SIZE];
    BootMetadata factory;
    BootMetadata pending;
    HOST_EXPECT(HostBuildInterruptionBaseline(
        baseline,
        &factory,
        &pending));

    memcpy(host_media, baseline, sizeof(host_media));
    host_fram_ready = true;
    host_read_calls = 0U;
    host_write_calls = 0U;
    host_fail_read_call = 1U;
    HOST_EXPECT(!BootMetadataStore_Init());
    BootMetadataStoreSnapshot snapshot;
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.last_result == BOOT_METADATA_STORE_RESULT_IO_ERROR);

    memcpy(host_media, baseline, sizeof(host_media));
    host_fram_ready = true;
    host_read_calls = 0U;
    host_write_calls = 0U;
    host_fail_read_call = 0U;
    host_corrupt_read_call = 0U;
    HOST_EXPECT(BootMetadataStore_Init());
    host_corrupt_read_call = host_read_calls + 1U;
    HOST_EXPECT(
        BootMetadataStore_Store(&pending) ==
        BOOT_METADATA_STORE_RESULT_VERIFICATION_FAILED
    );
    HOST_EXPECT(HostLoadEquals(&factory));
    HOST_EXPECT(BootMetadataStore_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.verification_failures == 1U);

    memcpy(host_media, baseline, sizeof(host_media));
    host_fram_ready = true;
    host_read_calls = 0U;
    host_write_calls = 0U;
    host_fail_read_call = 0U;
    host_corrupt_read_call = 0U;
    HOST_EXPECT(BootMetadataStore_Init());
    host_corrupt_read_call = host_read_calls + 2U;
    HOST_EXPECT(
        BootMetadataStore_Store(&pending) ==
        BOOT_METADATA_STORE_RESULT_VERIFICATION_FAILED
    );
    HOST_EXPECT(HostLoadEquals(&factory));
    host_corrupt_read_call = 0U;
    HOST_EXPECT(BootMetadataStore_Init());
    HOST_EXPECT(HostLoadEquals(&pending));
    return true;
}

static bool HostTestInvalidArguments(void)
{
    HostReset(true);
    HOST_EXPECT(BootMetadataStore_Init());
    BootMetadata metadata;
    HOST_EXPECT(HostFactoryMetadata(1U, &metadata));
    HOST_EXPECT(
        BootMetadataStore_Store(NULL) ==
        BOOT_METADATA_STORE_RESULT_INVALID_ARGUMENT
    );
    BootMetadata invalid = metadata;
    invalid.active_release_counter = 0U;
    HOST_EXPECT(
        BootMetadataStore_Store(&invalid) ==
        BOOT_METADATA_STORE_RESULT_INVALID_METADATA
    );
    uint32_t generation = 0U;
    HOST_EXPECT(
        BootMetadataStore_Load(NULL, &generation) ==
        BOOT_METADATA_STORE_RESULT_INVALID_ARGUMENT
    );
    HOST_EXPECT(
        BootMetadataStore_Load(&metadata, NULL) ==
        BOOT_METADATA_STORE_RESULT_INVALID_ARGUMENT
    );
    HOST_EXPECT(!BootMetadataStore_GetSnapshot(NULL));
    HOST_EXPECT(strcmp(
        BootMetadataStore_ResultToString(
            BOOT_METADATA_STORE_RESULT_VERIFICATION_FAILED),
        "VERIFICATION_FAILED") == 0);
    HOST_EXPECT(strcmp(
        BootMetadataStore_ResultToString(
            (BootMetadataStoreResult)0xFFU),
        "NONE") == 0);
    HOST_EXPECT(host_write_calls == 0U);

    BootMetadata current;
    HOST_EXPECT(HostFactoryMetadata(5U, &current));
    HOST_EXPECT(
        BootMetadataStore_Store(&current) ==
        BOOT_METADATA_STORE_RESULT_STORED
    );
    BootMetadata lower;
    HOST_EXPECT(HostFactoryMetadata(1U, &lower));
    HOST_EXPECT(
        BootMetadataStore_Store(&lower) ==
        BOOT_METADATA_STORE_RESULT_INVALID_METADATA
    );

    const BootImageIdentity candidate =
        HostIdentity(6U, 170000U, 0x61U);
    BootMetadata pending;
    BootMetadata installing;
    BootMetadata skipped_trial;
    HOST_EXPECT(
        BootPolicy_RequestInstall(
            &current,
            &candidate,
            BOOT_CANDIDATE_SLOT_A,
            1U,
            &pending) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(
        BootPolicy_RecordRecoveryVerified(&pending, &installing) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(
        BootPolicy_RecordInstallComplete(
            &installing,
            &candidate,
            &skipped_trial) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(
        BootMetadataStore_Store(&skipped_trial) ==
        BOOT_METADATA_STORE_RESULT_INVALID_METADATA
    );
    HOST_EXPECT(HostLoadEquals(&current));
    return true;
}

int main(void)
{
    if (!HostTestAbsentAndEmptyMedia() ||
        !HostTestExactRecordAndRotation() ||
        !HostTestCorruptionClasses() ||
        !HostTestGenerationSelection() ||
        !HostTestEveryWritePrefix() ||
        !HostTestIoAndVerificationFailures() ||
        !HostTestInvalidArguments())
    {
        return 1;
    }

    printf("Boot metadata store host tests: PASS assertions=%lu\n",
           (unsigned long)assertion_count);
    return 0;
}
