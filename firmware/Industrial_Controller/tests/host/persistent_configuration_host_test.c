/**
 * @file persistent_configuration_host_test.c
 * @brief Host fault-injection coverage for dual-slot configuration storage.
 */

#include "persistent_configuration.h"

#include "fram_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_SLOT_A_ADDRESS 0x0000U
#define HOST_SLOT_B_ADDRESS 0x0100U
#define HOST_HEADER_LENGTH 24U
#define HOST_PAYLOAD_OFFSET 24U
#define HOST_COMMIT_OFFSET 252U
#define HOST_MAGIC 0x47464349UL
#define HOST_MEDIA_VERSION 1U
#define HOST_VALID_COMMIT 0xA55AC33CUL
#define HOST_NO_WRITE_BUDGET SIZE_MAX

static uint8_t host_memory[FRAM_DEVICE_CAPACITY_BYTES];
static bool host_device_ready;
static size_t host_read_count;
static size_t host_write_count;
static size_t host_fail_read_call;
static size_t host_fail_write_call;
static size_t host_write_byte_budget;
static bool host_corrupt_reads;
static uint16_t host_corrupt_address;

static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

static void HostEncodeU16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)(value >> 8U);
}

static void HostEncodeU32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)(value >> 24U);
}

static uint16_t HostDecodeU16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] |
           ((uint16_t)bytes[1] << 8U);
}

static uint32_t HostDecodeU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void HostResetMedia(uint8_t fill)
{
    memset(host_memory, fill, sizeof(host_memory));
    host_device_ready = true;
    host_read_count = 0U;
    host_write_count = 0U;
    host_fail_read_call = 0U;
    host_fail_write_call = 0U;
    host_write_byte_budget = HOST_NO_WRITE_BUDGET;
    host_corrupt_reads = false;
    host_corrupt_address = 0U;
}

static void HostResetFaults(void)
{
    host_device_ready = true;
    host_read_count = 0U;
    host_write_count = 0U;
    host_fail_read_call = 0U;
    host_fail_write_call = 0U;
    host_write_byte_budget = HOST_NO_WRITE_BUDGET;
    host_corrupt_reads = false;
    host_corrupt_address = 0U;
}

bool FramDevice_Read(
    uint16_t address,
    uint8_t *data,
    size_t length
)
{
    host_read_count++;

    if (!host_device_ready ||
        ((host_fail_read_call != 0U) &&
         (host_read_count == host_fail_read_call)) ||
        (data == NULL) ||
        (length == 0U) ||
        ((size_t)address + length > sizeof(host_memory)))
    {
        return false;
    }

    memcpy(data, &host_memory[address], length);

    if (host_corrupt_reads &&
        ((size_t)host_corrupt_address >= (size_t)address) &&
        ((size_t)host_corrupt_address <
         ((size_t)address + length)))
    {
        data[host_corrupt_address - address] ^= 0x01U;
    }

    return true;
}

bool FramDevice_Write(
    uint16_t address,
    const uint8_t *data,
    size_t length
)
{
    host_write_count++;

    if (!host_device_ready ||
        ((host_fail_write_call != 0U) &&
         (host_write_count == host_fail_write_call)) ||
        (data == NULL) ||
        (length == 0U) ||
        ((size_t)address + length > sizeof(host_memory)))
    {
        return false;
    }

    if (host_write_byte_budget == HOST_NO_WRITE_BUDGET)
    {
        memcpy(&host_memory[address], data, length);
        return true;
    }

    const size_t bytes_to_write =
        (length > host_write_byte_budget) ?
            host_write_byte_budget :
            length;

    if (bytes_to_write > 0U)
    {
        memcpy(&host_memory[address], data, bytes_to_write);
        host_write_byte_budget -= bytes_to_write;
    }

    if (bytes_to_write != length)
    {
        host_device_ready = false;
        return false;
    }

    return true;
}

bool FramDevice_GetSnapshot(FramDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->initialized = true;
    snapshot->ready = host_device_ready;
    return true;
}

static void HostWriteRecord(
    uint16_t slot_address,
    uint32_t generation,
    uint16_t schema,
    const uint8_t *payload,
    size_t payload_length
)
{
    uint8_t header[HOST_HEADER_LENGTH] = {0U};

    HostEncodeU32(&header[0], HOST_MAGIC);
    HostEncodeU16(&header[4], HOST_MEDIA_VERSION);
    HostEncodeU16(&header[6], HOST_HEADER_LENGTH);
    HostEncodeU32(&header[8], generation);
    HostEncodeU16(&header[12], schema);
    HostEncodeU16(&header[14], (uint16_t)payload_length);
    HostEncodeU32(
        &header[16],
        PersistentConfiguration_CalculateCrc32(
            payload,
            payload_length
        )
    );
    HostEncodeU32(
        &header[20],
        PersistentConfiguration_CalculateCrc32(
            header,
            20U
        )
    );

    memcpy(&host_memory[slot_address], header, sizeof(header));
    memcpy(
        &host_memory[slot_address + HOST_PAYLOAD_OFFSET],
        payload,
        payload_length
    );
    HostEncodeU32(
        &host_memory[slot_address + HOST_COMMIT_OFFSET],
        HOST_VALID_COMMIT
    );
}

static PersistentConfigurationSnapshot HostSnapshot(void)
{
    PersistentConfigurationSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    HOST_EXPECT(PersistentConfiguration_GetSnapshot(&snapshot));
    return snapshot;
}

static void TestInitializationAndCrc(void)
{
    static const uint8_t check[] = "123456789";
    PersistentConfigurationSnapshot snapshot;
    uint8_t output[8] = {0xA5U};
    size_t output_length = 77U;

    HOST_EXPECT(
        PersistentConfiguration_CalculateCrc32(
            check,
            sizeof(check) - 1U) ==
        0xCBF43926UL
    );
    HOST_EXPECT(
        PersistentConfiguration_CalculateCrc32(NULL, 0U) == 0U
    );
    HOST_EXPECT(
        PersistentConfiguration_CalculateCrc32(NULL, 1U) == 0U
    );

    HostResetMedia(0xFFU);
    host_device_ready = false;
    HOST_EXPECT(!PersistentConfiguration_Init());
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_NOT_READY
    );

    HostResetMedia(0xFFU);
    HOST_EXPECT(PersistentConfiguration_Init());
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(!snapshot.slot_a_valid);
    HOST_EXPECT(!snapshot.slot_b_valid);
    HOST_EXPECT(snapshot.active_slot == PERSISTENT_CONFIGURATION_SLOT_NONE);
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND
    );
    HOST_EXPECT(output[0] == 0xA5U);
    HOST_EXPECT(output_length == 77U);
    HOST_EXPECT(!PersistentConfiguration_GetSnapshot(NULL));
}

static void TestBasicStoreLoadAndEncoding(void)
{
    uint8_t payload[PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH];
    uint8_t output[PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH];
    size_t output_length = 0U;

    for (size_t index = 0U; index < sizeof(payload); index++)
    {
        payload[index] = (uint8_t)(index ^ 0x5AU);
    }

    HostResetMedia(0xFFU);
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Store(
            0x1234U,
            payload,
            sizeof(payload)) ==
        PERSISTENT_CONFIGURATION_STORE_STORED
    );

    HOST_EXPECT(HostDecodeU32(&host_memory[0x0000U]) == HOST_MAGIC);
    HOST_EXPECT(HostDecodeU16(&host_memory[0x0004U]) == HOST_MEDIA_VERSION);
    HOST_EXPECT(HostDecodeU16(&host_memory[0x0006U]) == HOST_HEADER_LENGTH);
    HOST_EXPECT(HostDecodeU32(&host_memory[0x0008U]) == 1U);
    HOST_EXPECT(HostDecodeU16(&host_memory[0x000CU]) == 0x1234U);
    HOST_EXPECT(HostDecodeU16(&host_memory[0x000EU]) == sizeof(payload));
    HOST_EXPECT(
        HostDecodeU32(&host_memory[HOST_COMMIT_OFFSET]) ==
        HOST_VALID_COMMIT
    );
    HOST_EXPECT(
        memcmp(
            &host_memory[HOST_PAYLOAD_OFFSET],
            payload,
            sizeof(payload)) == 0
    );

    memset(output, 0, sizeof(output));
    HOST_EXPECT(
        PersistentConfiguration_Load(
            0x1234U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_LOADED
    );
    HOST_EXPECT(output_length == sizeof(payload));
    HOST_EXPECT(memcmp(output, payload, sizeof(payload)) == 0);

    const PersistentConfigurationSnapshot snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.slot_a_valid);
    HOST_EXPECT(!snapshot.slot_b_valid);
    HOST_EXPECT(snapshot.active_slot == PERSISTENT_CONFIGURATION_SLOT_A);
    HOST_EXPECT(snapshot.active_generation == 1U);
    HOST_EXPECT(snapshot.active_schema_version == 0x1234U);
    HOST_EXPECT(snapshot.active_payload_length == sizeof(payload));
}

static void TestAlternationAndUnchanged(void)
{
    const uint8_t first[] = {1U, 2U, 3U};
    const uint8_t second[] = {4U, 5U, 6U};
    const uint8_t third[] = {7U, 8U, 9U};

    HostResetMedia(0xFFU);
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Store(1U, first, sizeof(first)) ==
        PERSISTENT_CONFIGURATION_STORE_STORED
    );
    HOST_EXPECT(HostSnapshot().active_slot == PERSISTENT_CONFIGURATION_SLOT_A);

    HOST_EXPECT(
        PersistentConfiguration_Store(1U, second, sizeof(second)) ==
        PERSISTENT_CONFIGURATION_STORE_STORED
    );
    HOST_EXPECT(HostSnapshot().active_slot == PERSISTENT_CONFIGURATION_SLOT_B);
    HOST_EXPECT(HostSnapshot().active_generation == 2U);

    HOST_EXPECT(
        PersistentConfiguration_Store(1U, third, sizeof(third)) ==
        PERSISTENT_CONFIGURATION_STORE_STORED
    );
    HOST_EXPECT(HostSnapshot().active_slot == PERSISTENT_CONFIGURATION_SLOT_A);
    HOST_EXPECT(HostSnapshot().active_generation == 3U);

    const size_t writes_before = host_write_count;
    HOST_EXPECT(
        PersistentConfiguration_Store(1U, third, sizeof(third)) ==
        PERSISTENT_CONFIGURATION_STORE_UNCHANGED
    );
    HOST_EXPECT(host_write_count == writes_before);
    HOST_EXPECT(HostSnapshot().active_generation == 3U);
    HOST_EXPECT(HostSnapshot().unchanged_stores == 1U);
}

static void HostExpectFallbackAfterCorruption(
    uint16_t corrupt_address,
    uint8_t xor_mask
)
{
    const uint8_t old_payload[] = {0x10U, 0x11U, 0x12U};
    const uint8_t new_payload[] = {0x20U, 0x21U, 0x22U};
    uint8_t output[8] = {0U};
    size_t output_length = 0U;

    HostResetMedia(0xFFU);
    HostWriteRecord(
        HOST_SLOT_A_ADDRESS,
        1U,
        7U,
        old_payload,
        sizeof(old_payload)
    );
    HostWriteRecord(
        HOST_SLOT_B_ADDRESS,
        2U,
        7U,
        new_payload,
        sizeof(new_payload)
    );
    host_memory[corrupt_address] ^= xor_mask;

    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Load(
            7U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_RECOVERED
    );
    HOST_EXPECT(output_length == sizeof(old_payload));
    HOST_EXPECT(memcmp(output, old_payload, sizeof(old_payload)) == 0);
}

static void TestCorruptionRecovery(void)
{
    HostExpectFallbackAfterCorruption(
        HOST_SLOT_B_ADDRESS,
        0x01U
    );
    HostExpectFallbackAfterCorruption(
        HOST_SLOT_B_ADDRESS + 4U,
        0x01U
    );
    HostExpectFallbackAfterCorruption(
        HOST_SLOT_B_ADDRESS + 14U,
        0xFFU
    );
    HostExpectFallbackAfterCorruption(
        HOST_SLOT_B_ADDRESS + 20U,
        0x01U
    );
    HostExpectFallbackAfterCorruption(
        HOST_SLOT_B_ADDRESS + HOST_PAYLOAD_OFFSET,
        0x01U
    );
}

static void TestTornWriteRecovery(void)
{
    const uint8_t old_payload[] = {0x31U, 0x32U, 0x33U, 0x34U};
    const uint8_t new_payload[] =
    {
        0x41U, 0x42U, 0x43U, 0x44U,
        0x45U, 0x46U, 0x47U, 0x48U
    };
    uint8_t baseline[FRAM_DEVICE_CAPACITY_BYTES];
    const size_t complete_write_bytes =
        4U + HOST_HEADER_LENGTH + sizeof(new_payload) + 4U;

    HostResetMedia(0xFFU);
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Store(
            1U,
            old_payload,
            sizeof(old_payload)) ==
        PERSISTENT_CONFIGURATION_STORE_STORED
    );
    memcpy(baseline, host_memory, sizeof(baseline));

    for (size_t budget = 0U;
         budget < complete_write_bytes;
         budget++)
    {
        memcpy(host_memory, baseline, sizeof(host_memory));
        HostResetFaults();
        HOST_EXPECT(PersistentConfiguration_Init());
        host_write_byte_budget = budget;

        HOST_EXPECT(
            PersistentConfiguration_Store(
                1U,
                new_payload,
                sizeof(new_payload)) !=
            PERSISTENT_CONFIGURATION_STORE_STORED
        );

        host_device_ready = true;
        host_write_byte_budget = HOST_NO_WRITE_BUDGET;
        host_fail_write_call = 0U;
        host_fail_read_call = 0U;
        HOST_EXPECT(PersistentConfiguration_Init());

        uint8_t output[16] = {0U};
        size_t output_length = 0U;
        const PersistentConfigurationLoadResult load_result =
            PersistentConfiguration_Load(
                1U,
                output,
                sizeof(output),
                &output_length
            );

        HOST_EXPECT(
            (load_result ==
             PERSISTENT_CONFIGURATION_LOAD_LOADED) ||
            (load_result ==
             PERSISTENT_CONFIGURATION_LOAD_RECOVERED)
        );
        HOST_EXPECT(output_length == sizeof(old_payload));
        HOST_EXPECT(
            memcmp(output, old_payload, sizeof(old_payload)) == 0
        );
    }
}

static void TestVerificationAndIoFailures(void)
{
    const uint8_t old_payload[] = {1U, 2U, 3U};
    const uint8_t new_payload[] = {4U, 5U, 6U};
    uint8_t output[8] = {0U};
    size_t output_length = 0U;

    HostResetMedia(0xFFU);
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Store(
            1U,
            old_payload,
            sizeof(old_payload)) ==
        PERSISTENT_CONFIGURATION_STORE_STORED
    );

    host_corrupt_reads = true;
    host_corrupt_address = HOST_SLOT_B_ADDRESS + HOST_PAYLOAD_OFFSET;
    HOST_EXPECT(
        PersistentConfiguration_Store(
            1U,
            new_payload,
            sizeof(new_payload)) ==
        PERSISTENT_CONFIGURATION_STORE_VERIFICATION_FAILED
    );
    host_corrupt_reads = false;
    HOST_EXPECT(
        HostDecodeU32(
            &host_memory[HOST_SLOT_B_ADDRESS + HOST_COMMIT_OFFSET]) !=
        HOST_VALID_COMMIT
    );

    HostResetFaults();
    HOST_EXPECT(PersistentConfiguration_Init());
    host_fail_write_call = host_write_count + 4U;
    HOST_EXPECT(
        PersistentConfiguration_Store(
            1U,
            new_payload,
            sizeof(new_payload)) ==
        PERSISTENT_CONFIGURATION_STORE_IO_ERROR
    );

    HostResetFaults();
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) !=
        PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND
    );
    HOST_EXPECT(output_length == sizeof(old_payload));
    HOST_EXPECT(memcmp(output, old_payload, sizeof(old_payload)) == 0);

    HostResetFaults();
    host_fail_read_call = 1U;
    HOST_EXPECT(!PersistentConfiguration_Init());
}

static void TestSchemaConflictAndGeneration(void)
{
    const uint8_t first[] = {0x11U, 0x12U};
    const uint8_t second[] = {0x21U, 0x22U};
    uint8_t output[8] = {0xA5U};
    size_t output_length = 99U;

    HostResetMedia(0xFFU);
    HostWriteRecord(HOST_SLOT_A_ADDRESS, 1U, 1U, first, sizeof(first));
    HostWriteRecord(HOST_SLOT_B_ADDRESS, 2U, 2U, second, sizeof(second));
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_SCHEMA_MISMATCH
    );
    HOST_EXPECT(output[0] == 0xA5U);
    HOST_EXPECT(output_length == 99U);

    HostResetMedia(0xFFU);
    HostWriteRecord(HOST_SLOT_A_ADDRESS, 10U, 1U, first, sizeof(first));
    HostWriteRecord(HOST_SLOT_B_ADDRESS, 10U, 1U, first, sizeof(first));
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_LOADED
    );

    HostResetMedia(0xFFU);
    HostWriteRecord(HOST_SLOT_A_ADDRESS, 10U, 1U, first, sizeof(first));
    HostWriteRecord(HOST_SLOT_B_ADDRESS, 10U, 1U, second, sizeof(second));
    HOST_EXPECT(PersistentConfiguration_Init());
    output[0] = 0xA5U;
    output_length = 99U;
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_CONFLICT
    );
    HOST_EXPECT(output[0] == 0xA5U);
    HOST_EXPECT(output_length == 99U);

    HostResetMedia(0xFFU);
    HostWriteRecord(
        HOST_SLOT_A_ADDRESS,
        UINT32_MAX,
        1U,
        first,
        sizeof(first)
    );
    HostWriteRecord(HOST_SLOT_B_ADDRESS, 0U, 1U, second, sizeof(second));
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(HostSnapshot().active_slot == PERSISTENT_CONFIGURATION_SLOT_B);
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_LOADED
    );
    HOST_EXPECT(memcmp(output, second, sizeof(second)) == 0);

    HostResetMedia(0xFFU);
    HostWriteRecord(HOST_SLOT_A_ADDRESS, 0U, 1U, first, sizeof(first));
    HostWriteRecord(
        HOST_SLOT_B_ADDRESS,
        0x80000000UL,
        1U,
        second,
        sizeof(second)
    );
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_CONFLICT
    );
}

static void TestArgumentsCapacityAndCounters(void)
{
    const uint8_t payload[] = {1U, 2U, 3U, 4U};
    uint8_t output[8] = {0x5AU};
    size_t output_length = 88U;

    HostResetMedia(0xFFU);
    HOST_EXPECT(PersistentConfiguration_Init());
    HOST_EXPECT(
        PersistentConfiguration_Store(1U, payload, sizeof(payload)) ==
        PERSISTENT_CONFIGURATION_STORE_STORED
    );

    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            3U,
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_BUFFER_TOO_SMALL
    );
    HOST_EXPECT(output[0] == 0x5AU);
    HOST_EXPECT(output_length == 88U);

    HOST_EXPECT(
        PersistentConfiguration_Load(
            0U,
            output,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT
    );
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            NULL,
            sizeof(output),
            &output_length) ==
        PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT
    );
    HOST_EXPECT(
        PersistentConfiguration_Load(
            1U,
            output,
            sizeof(output),
            NULL) ==
        PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT
    );
    HOST_EXPECT(
        PersistentConfiguration_Store(0U, payload, sizeof(payload)) ==
        PERSISTENT_CONFIGURATION_STORE_INVALID_ARGUMENT
    );
    HOST_EXPECT(
        PersistentConfiguration_Store(1U, NULL, sizeof(payload)) ==
        PERSISTENT_CONFIGURATION_STORE_INVALID_ARGUMENT
    );
    HOST_EXPECT(
        PersistentConfiguration_Store(1U, payload, 0U) ==
        PERSISTENT_CONFIGURATION_STORE_INVALID_ARGUMENT
    );
    HOST_EXPECT(
        PersistentConfiguration_Store(
            1U,
            payload,
            PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH + 1U) ==
        PERSISTENT_CONFIGURATION_STORE_INVALID_ARGUMENT
    );

    for (uint8_t index = 0U; index < 5U; index++)
    {
        HOST_EXPECT(
            PersistentConfiguration_Load(
                0U,
                output,
                sizeof(output),
                &output_length) ==
            PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT
        );
    }

    const PersistentConfigurationSnapshot snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.load_attempts == 2U);
    HOST_EXPECT(snapshot.invalid_argument_failures == 2U);
    HOST_EXPECT(snapshot.capacity_failures == 1U);
    HOST_EXPECT(snapshot.store_attempts == 2U);
    HOST_EXPECT(
        strcmp(
            PersistentConfiguration_SlotToString(
                PERSISTENT_CONFIGURATION_SLOT_A),
            "A") == 0
    );
    HOST_EXPECT(
        strcmp(
            PersistentConfiguration_SlotToString(
                PERSISTENT_CONFIGURATION_SLOT_B),
            "B") == 0
    );
    HOST_EXPECT(
        strcmp(
            PersistentConfiguration_SlotToString(
                PERSISTENT_CONFIGURATION_SLOT_NONE),
            "NONE") == 0
    );
}

int main(void)
{
    TestInitializationAndCrc();
    TestBasicStoreLoadAndEncoding();
    TestAlternationAndUnchanged();
    TestCorruptionRecovery();
    TestTornWriteRecovery();
    TestVerificationAndIoFailures();
    TestSchemaConflictAndGeneration();
    TestArgumentsCapacityAndCounters();

    if (host_failure_count == 0U)
    {
        (void)printf(
            "PASS persistent_configuration_host_test assertions=%lu\n",
            (unsigned long)host_assertion_count
        );
        return 0;
    }

    (void)printf(
        "FAIL persistent_configuration_host_test failures=%lu assertions=%lu\n",
        (unsigned long)host_failure_count,
        (unsigned long)host_assertion_count
    );
    return 1;
}
