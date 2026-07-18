/**
 * @file persistent_operating_counters_host_test.c
 * @brief Host recovery and fault-injection tests for operating counters.
 */

#include "persistent_operating_counters.h"

#include "fram_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_MEDIA_LENGTH       32768U
#define HOST_STORAGE_BASE       0x0400U
#define HOST_SLOT_LENGTH        128U
#define HOST_BODY_LENGTH        124U
#define HOST_COMMIT_OFFSET      124U
#define HOST_MAGIC              0x544E4349UL
#define HOST_VALID_COMMIT       0xA75BC43DUL
#define HOST_CRC_POLYNOMIAL     0xEDB88320UL
#define HOST_OPERATION_CAPACITY 128U

typedef enum
{
    HOST_OPERATION_READ = 0,
    HOST_OPERATION_WRITE
} HostOperationType;

typedef struct
{
    HostOperationType type;
    uint16_t address;
    size_t length;
    uint8_t first_byte;
} HostOperation;

static uint8_t host_media[HOST_MEDIA_LENGTH];
static HostOperation host_operations[HOST_OPERATION_CAPACITY];
static bool host_device_ready;
static uint32_t host_read_count;
static uint32_t host_write_count;
static uint32_t host_fail_read_number;
static uint32_t host_fail_write_number;
static uint32_t host_corrupt_read_number;
static uint32_t host_assertion_count;
static uint32_t host_failure_count;
static size_t host_operation_count;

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

static void HostLogOperation(
    HostOperationType type,
    uint16_t address,
    size_t length,
    uint8_t first_byte
)
{
    if (host_operation_count >= HOST_OPERATION_CAPACITY)
    {
        HOST_EXPECT(false);
        return;
    }

    host_operations[host_operation_count].type = type;
    host_operations[host_operation_count].address = address;
    host_operations[host_operation_count].length = length;
    host_operations[host_operation_count].first_byte = first_byte;
    host_operation_count++;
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

bool FramDevice_Read(
    uint16_t address,
    uint8_t *data,
    size_t length
)
{
    host_read_count++;
    HostLogOperation(HOST_OPERATION_READ, address, length, 0U);

    if ((host_fail_read_number != 0U) &&
        (host_read_count == host_fail_read_number))
    {
        return false;
    }

    HOST_EXPECT(data != NULL);
    HOST_EXPECT(length > 0U);
    HOST_EXPECT((size_t)address + length <= sizeof(host_media));

    if ((data == NULL) ||
        (length == 0U) ||
        ((size_t)address + length > sizeof(host_media)))
    {
        return false;
    }

    memcpy(data, &host_media[address], length);

    if ((host_corrupt_read_number != 0U) &&
        (host_read_count == host_corrupt_read_number))
    {
        data[0] ^= 0x01U;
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
    HostLogOperation(
        HOST_OPERATION_WRITE,
        address,
        length,
        (data != NULL) ? data[0] : 0U
    );

    if ((host_fail_write_number != 0U) &&
        (host_write_count == host_fail_write_number))
    {
        return false;
    }

    HOST_EXPECT(data != NULL);
    HOST_EXPECT(length > 0U);
    HOST_EXPECT((size_t)address + length <= sizeof(host_media));

    if ((data == NULL) ||
        (length == 0U) ||
        ((size_t)address + length > sizeof(host_media)))
    {
        return false;
    }

    memcpy(&host_media[address], data, length);
    return true;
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

static void HostEncodeU64(uint8_t *bytes, uint64_t value)
{
    HostEncodeU32(bytes, (uint32_t)(value & UINT32_MAX));
    HostEncodeU32(&bytes[4], (uint32_t)(value >> 32U));
}

static uint32_t HostDecodeU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static uint64_t HostDecodeU64(const uint8_t *bytes)
{
    return (uint64_t)HostDecodeU32(bytes) |
           ((uint64_t)HostDecodeU32(&bytes[4]) << 32U);
}

static uint32_t HostCalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    uint32_t crc = 0xFFFFFFFFUL;

    for (size_t index = 0U; index < length; index++)
    {
        crc ^= (uint32_t)data[index];

        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            crc = (crc & 1U) != 0U ?
                (crc >> 1U) ^ HOST_CRC_POLYNOMIAL :
                crc >> 1U;
        }
    }

    return crc ^ 0xFFFFFFFFUL;
}

static uint8_t *HostSlot(uint8_t slot_index)
{
    return &host_media[
        HOST_STORAGE_BASE + ((size_t)slot_index * HOST_SLOT_LENGTH)
    ];
}

static void HostCreateRecord(
    uint8_t slot_index,
    uint32_t generation,
    uint32_t boot_count,
    uint64_t run_time_ms,
    uint32_t value_base,
    ResetCause last_reset_cause,
    bool running
)
{
    uint8_t *const slot = HostSlot(slot_index);
    memset(slot, 0, HOST_SLOT_LENGTH);
    HostEncodeU32(&slot[0], HOST_MAGIC);
    HostEncodeU16(&slot[4], 1U);
    HostEncodeU16(&slot[6], HOST_SLOT_LENGTH);
    HostEncodeU32(&slot[8], generation);
    HostEncodeU32(&slot[12], boot_count);
    HostEncodeU64(&slot[16], run_time_ms);
    HostEncodeU32(&slot[24], value_base + 1U);
    HostEncodeU32(&slot[28], value_base + 2U);
    HostEncodeU32(&slot[32], value_base + 3U);

    for (uint8_t cause = 0U;
         cause < PERSISTENT_OPERATING_COUNTERS_RESET_CAUSE_COUNT;
         cause++)
    {
        HostEncodeU32(
            &slot[36U + ((size_t)cause * 4U)],
            value_base + 10U + cause
        );
    }

    slot[60] = (uint8_t)last_reset_cause;
    slot[61] = running ? 1U : 0U;
    HostEncodeU32(&slot[120], HostCalculateCrc32(slot, 120U));
    HostEncodeU32(&slot[124], HOST_VALID_COMMIT);
}

static PersistentOperatingCountersSnapshot HostGetSnapshot(void)
{
    PersistentOperatingCountersSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    HOST_EXPECT(PersistentOperatingCounters_GetSnapshot(&snapshot));
    return snapshot;
}

static void HostReset(bool device_ready)
{
    memset(host_media, 0xFF, sizeof(host_media));
    memset(host_operations, 0, sizeof(host_operations));
    host_device_ready = device_ready;
    host_read_count = 0U;
    host_write_count = 0U;
    host_fail_read_number = 0U;
    host_fail_write_number = 0U;
    host_corrupt_read_number = 0U;
    host_operation_count = 0U;
}

static void HostDriveSuccessfulWrite(uint32_t now_ms)
{
    PersistentOperatingCounters_Process(now_ms);
    PersistentOperatingCounters_Process(now_ms);
    PersistentOperatingCounters_Process(now_ms);
    PersistentOperatingCounters_Process(now_ms);
    PersistentOperatingCounters_Process(now_ms);
    PersistentOperatingCounters_Process(now_ms);
}

static void HostTestBlankInitializationAndAddressRange(void)
{
    for (uint8_t cause = 0U;
         cause < PERSISTENT_OPERATING_COUNTERS_RESET_CAUSE_COUNT;
         cause++)
    {
        HostReset(true);
        HOST_EXPECT(PersistentOperatingCounters_Init(
            (ResetCause)cause,
            SYSTEM_STATE_INITIALIZING,
            100U
        ));

        const PersistentOperatingCountersSnapshot snapshot =
            HostGetSnapshot();
        HOST_EXPECT(snapshot.initialized);
        HOST_EXPECT(snapshot.ready);
        HOST_EXPECT(snapshot.boot_count == 1U);
        HOST_EXPECT(snapshot.last_reset_cause == (ResetCause)cause);
        HOST_EXPECT(snapshot.reset_cause_counts[cause] == 1U);
        HOST_EXPECT(snapshot.checkpoint_pending);
        HOST_EXPECT(host_read_count ==
                    PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT);
        HOST_EXPECT(host_write_count == 0U);

        for (uint8_t slot = 0U;
             slot < PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT;
             slot++)
        {
            HOST_EXPECT(host_operations[slot].type == HOST_OPERATION_READ);
            HOST_EXPECT(host_operations[slot].address ==
                        HOST_STORAGE_BASE +
                        ((uint16_t)slot * HOST_SLOT_LENGTH));
            HOST_EXPECT(host_operations[slot].length == HOST_SLOT_LENGTH);
        }
    }
}

static void HostTestCommitOrderingAndFormat(void)
{
    HostReset(true);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_POWER_ON_OR_BROWNOUT,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));
    const size_t first_write_operation = host_operation_count;

    PersistentOperatingCounters_Process(0U);
    HOST_EXPECT(host_operation_count == first_write_operation);

    for (uint8_t phase = 0U; phase < 5U; phase++)
    {
        const size_t before = host_operation_count;
        PersistentOperatingCounters_Process(0U);
        HOST_EXPECT(host_operation_count == before + 1U);
    }

    const PersistentOperatingCountersSnapshot snapshot =
        HostGetSnapshot();
    HOST_EXPECT(snapshot.successful_writes == 1U);
    HOST_EXPECT(!snapshot.write_active);
    HOST_EXPECT(!snapshot.checkpoint_pending);
    HOST_EXPECT(snapshot.newest_slot_index == 0U);
    HOST_EXPECT(snapshot.newest_generation == 1U);
    HOST_EXPECT(host_operations[first_write_operation].type ==
                HOST_OPERATION_WRITE);
    HOST_EXPECT(host_operations[first_write_operation].address ==
                HOST_STORAGE_BASE + HOST_COMMIT_OFFSET);
    HOST_EXPECT(host_operations[first_write_operation].length == 4U);
    HOST_EXPECT(host_operations[first_write_operation].first_byte == 0U);
    HOST_EXPECT(host_operations[first_write_operation + 1U].address ==
                HOST_STORAGE_BASE);
    HOST_EXPECT(host_operations[first_write_operation + 1U].length ==
                HOST_BODY_LENGTH);
    HOST_EXPECT(host_operations[first_write_operation + 3U].address ==
                HOST_STORAGE_BASE + HOST_COMMIT_OFFSET);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[0]) == HOST_MAGIC);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[124]) == HOST_VALID_COMMIT);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[120]) ==
                HostCalculateCrc32(HostSlot(0U), 120U));
    HOST_EXPECT(HostDecodeU64(&HostSlot(0U)[16]) == 0U);
}

static void HostTestNewestRecoveryAndCorruptFallback(void)
{
    HostReset(true);
    HostCreateRecord(0U, 5U, 10U, 1000U, 10U, RESET_CAUSE_PIN, false);
    HostCreateRecord(3U, 7U, 20U, 2000U, 20U, RESET_CAUSE_SOFTWARE, false);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));

    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.newest_slot_index == 3U);
    HOST_EXPECT(snapshot.newest_generation == 7U);
    HOST_EXPECT(snapshot.next_slot_index == 4U);
    HOST_EXPECT(snapshot.next_generation == 8U);
    HOST_EXPECT(snapshot.boot_count == 21U);
    HOST_EXPECT(snapshot.total_run_time_ms == 2000U);

    HostReset(true);
    HostCreateRecord(0U, 10U, 30U, 3000U, 30U, RESET_CAUSE_PIN, false);
    HostCreateRecord(1U, 11U, 40U, 4000U, 40U, RESET_CAUSE_PIN, false);
    HostSlot(1U)[120] ^= 0x01U;
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_SOFTWARE,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.newest_generation == 10U);
    HOST_EXPECT(snapshot.boot_count == 31U);
    HOST_EXPECT(snapshot.scan_crc_failures == 1U);

    HostReset(true);
    HostCreateRecord(0U, 10U, 50U, 5000U, 50U, RESET_CAUSE_PIN, false);
    HostCreateRecord(1U, 11U, 60U, 6000U, 60U, RESET_CAUSE_PIN, false);
    memset(&HostSlot(1U)[124], 0, 4U);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_SOFTWARE,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.newest_generation == 10U);
    HOST_EXPECT(snapshot.boot_count == 51U);
    HOST_EXPECT(snapshot.scanned_uncommitted_records == 7U);
}

static void HostTestGenerationConflicts(void)
{
    HostReset(true);
    HostCreateRecord(0U, 9U, 1U, 0U, 1U, RESET_CAUSE_PIN, false);
    HostCreateRecord(1U, 9U, 2U, 0U, 2U, RESET_CAUSE_PIN, false);
    HOST_EXPECT(!PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));
    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.recovery_conflict);
    HOST_EXPECT(snapshot.writes_disabled);
    HOST_EXPECT(!snapshot.ready);

    HostReset(true);
    HostCreateRecord(0U, 0U, 1U, 0U, 1U, RESET_CAUSE_PIN, false);
    HostCreateRecord(
        1U,
        0x80000000UL,
        1U,
        0U,
        1U,
        RESET_CAUSE_PIN,
        false
    );
    HOST_EXPECT(!PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.recovery_conflict);
    HOST_EXPECT(snapshot.writes_disabled);

    HostReset(true);
    HostCreateRecord(0U, 0U, 1U, 0U, 1U, RESET_CAUSE_PIN, false);
    HostCreateRecord(1U, 0x70000000UL, 1U, 0U, 1U, RESET_CAUSE_PIN, false);
    HostCreateRecord(2U, 0xE0000000UL, 1U, 0U, 1U, RESET_CAUSE_PIN, false);
    HOST_EXPECT(!PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.recovery_conflict);
}

static void HostTestRunAccountingAndCheckpoint(void)
{
    HostReset(true);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_POWER_ON_OR_BROWNOUT,
        SYSTEM_STATE_STANDBY,
        100U
    ));
    HostDriveSuccessfulWrite(100U);

    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 110U);
    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.running);
    HOST_EXPECT(snapshot.run_entry_count == 1U);
    HOST_EXPECT(snapshot.total_run_time_ms == 0U);
    HOST_EXPECT(snapshot.checkpoint_pending);

    HostDriveSuccessfulWrite(110U);
    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 1109U);
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.total_run_time_ms == 999U);
    HOST_EXPECT(!snapshot.checkpoint_pending);

    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 10110U);
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.total_run_time_ms == 10000U);
    HOST_EXPECT(snapshot.checkpoint_pending);

    PersistentOperatingCounters_Observe(SYSTEM_STATE_STANDBY, 10610U);
    snapshot = HostGetSnapshot();
    HOST_EXPECT(!snapshot.running);
    HOST_EXPECT(snapshot.run_exit_count == 1U);
    HOST_EXPECT(snapshot.total_run_time_ms == 10500U);
}

static void HostTestTickWraparound(void)
{
    HostReset(true);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_STANDBY,
        0xFFFFFFF0UL
    ));
    PersistentOperatingCounters_Observe(
        SYSTEM_STATE_RUNNING,
        0xFFFFFFF5UL
    );
    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 0x10U);
    PersistentOperatingCounters_Observe(SYSTEM_STATE_STANDBY, 0x20U);
    const PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.total_run_time_ms == 43U);
    HOST_EXPECT(snapshot.run_entry_count == 1U);
    HOST_EXPECT(snapshot.run_exit_count == 1U);
}

static void HostTestInterruptedRunAndSaturation(void)
{
    HostReset(true);
    HostCreateRecord(
        0U,
        1U,
        UINT32_MAX,
        UINT64_MAX - 5U,
        0U,
        RESET_CAUSE_INDEPENDENT_WATCHDOG,
        true
    );
    HostEncodeU32(&HostSlot(0U)[24], UINT32_MAX);
    HostEncodeU32(&HostSlot(0U)[32], UINT32_MAX);
    HostEncodeU32(&HostSlot(0U)[52], UINT32_MAX);
    HostEncodeU32(
        &HostSlot(0U)[120],
        HostCalculateCrc32(HostSlot(0U), 120U)
    );
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_INDEPENDENT_WATCHDOG,
        SYSTEM_STATE_STANDBY,
        0U
    ));
    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.boot_count == UINT32_MAX);
    HOST_EXPECT(snapshot.interrupted_run_count == UINT32_MAX);
    HOST_EXPECT(snapshot.reset_cause_counts[
                    RESET_CAUSE_INDEPENDENT_WATCHDOG] == UINT32_MAX);
    HOST_EXPECT(!snapshot.running);

    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 1U);
    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 20U);
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.total_run_time_ms == UINT64_MAX);
    HOST_EXPECT(snapshot.run_entry_count == UINT32_MAX);
}

static void HostTestCoalescedWrite(void)
{
    HostReset(true);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_STANDBY,
        0U
    ));
    PersistentOperatingCounters_Process(0U);
    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 1U);

    for (uint8_t phase = 0U; phase < 5U; phase++)
    {
        PersistentOperatingCounters_Process(1U);
    }

    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.successful_writes == 1U);
    HOST_EXPECT(snapshot.checkpoint_pending);
    HOST_EXPECT(snapshot.coalesced_checkpoint_requests >= 1U);
    HOST_EXPECT(HostSlot(0U)[61] == 0U);

    HostDriveSuccessfulWrite(2U);
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.successful_writes == 2U);
    HOST_EXPECT(!snapshot.checkpoint_pending);
    HOST_EXPECT(HostSlot(1U)[61] == 1U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(1U)[24]) == 1U);
}

static void HostTestRetryLimit(void)
{
    HostReset(true);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_STANDBY,
        0U
    ));

    PersistentOperatingCounters_Process(0U);
    host_fail_write_number = host_write_count + 1U;
    PersistentOperatingCounters_Process(0U);
    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.failed_writes == 1U);
    HOST_EXPECT(snapshot.retry_waiting);

    const uint32_t writes_after_first_failure = host_write_count;
    PersistentOperatingCounters_Process(999U);
    HOST_EXPECT(host_write_count == writes_after_first_failure);

    PersistentOperatingCounters_Process(1000U);
    host_fail_write_number = host_write_count + 1U;
    PersistentOperatingCounters_Process(1000U);
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.failed_writes == 2U);
    HOST_EXPECT(snapshot.retry_waiting);

    PersistentOperatingCounters_Process(2000U);
    host_fail_write_number = host_write_count + 1U;
    PersistentOperatingCounters_Process(2000U);
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.failed_writes == 3U);
    HOST_EXPECT(snapshot.writes_disabled);
    HOST_EXPECT(!snapshot.retry_waiting);
    HOST_EXPECT(!PersistentOperatingCounters_HasPendingWork());

    const uint32_t writes_after_disable = host_write_count;
    PersistentOperatingCounters_Process(5000U);
    HOST_EXPECT(host_write_count == writes_after_disable);
}

static void HostTestGenerationWraparound(void)
{
    HostReset(true);
    HostCreateRecord(
        7U,
        UINT32_MAX,
        10U,
        100U,
        1U,
        RESET_CAUSE_PIN,
        false
    );
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_SOFTWARE,
        SYSTEM_STATE_STANDBY,
        0U
    ));
    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.next_slot_index == 0U);
    HOST_EXPECT(snapshot.next_generation == 0U);
    HostDriveSuccessfulWrite(0U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[8]) == 0U);

    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_STANDBY,
        1U
    ));
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.newest_slot_index == 0U);
    HOST_EXPECT(snapshot.newest_generation == 0U);
}

static void HostTestUnavailableAndScanFailure(void)
{
    HostReset(false);
    HOST_EXPECT(!PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_STANDBY,
        0U
    ));
    PersistentOperatingCounters_Observe(SYSTEM_STATE_RUNNING, 10U);
    PersistentOperatingCounters_Observe(SYSTEM_STATE_STANDBY, 20U);
    PersistentOperatingCounters_Process(20U);
    PersistentOperatingCountersSnapshot snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.writes_disabled);
    HOST_EXPECT(snapshot.boot_count == 1U);
    HOST_EXPECT(snapshot.total_run_time_ms == 10U);
    HOST_EXPECT(host_read_count == 0U);
    HOST_EXPECT(host_write_count == 0U);

    HostReset(true);
    host_fail_read_number = 3U;
    HOST_EXPECT(!PersistentOperatingCounters_Init(
        RESET_CAUSE_PIN,
        SYSTEM_STATE_STANDBY,
        0U
    ));
    snapshot = HostGetSnapshot();
    HOST_EXPECT(snapshot.recovery_io_failures == 1U);
    HOST_EXPECT(snapshot.writes_disabled);
    HOST_EXPECT(host_read_count == 3U);
    HOST_EXPECT(host_write_count == 0U);
}

static void HostTestSnapshotHasNoMediaAccess(void)
{
    HostReset(true);
    HOST_EXPECT(PersistentOperatingCounters_Init(
        RESET_CAUSE_UNKNOWN,
        SYSTEM_STATE_INITIALIZING,
        0U
    ));
    const uint32_t reads_before = host_read_count;
    const uint32_t writes_before = host_write_count;
    PersistentOperatingCountersSnapshot snapshot;
    HOST_EXPECT(PersistentOperatingCounters_GetSnapshot(&snapshot));
    HOST_EXPECT(PersistentOperatingCounters_GetSnapshot(&snapshot));
    HOST_EXPECT(!PersistentOperatingCounters_GetSnapshot(NULL));
    HOST_EXPECT(host_read_count == reads_before);
    HOST_EXPECT(host_write_count == writes_before);
}

int main(void)
{
    HostTestBlankInitializationAndAddressRange();
    HostTestCommitOrderingAndFormat();
    HostTestNewestRecoveryAndCorruptFallback();
    HostTestGenerationConflicts();
    HostTestRunAccountingAndCheckpoint();
    HostTestTickWraparound();
    HostTestInterruptedRunAndSaturation();
    HostTestCoalescedWrite();
    HostTestRetryLimit();
    HostTestGenerationWraparound();
    HostTestUnavailableAndScanFailure();
    HostTestSnapshotHasNoMediaAccess();

    if (host_failure_count != 0U)
    {
        (void)printf(
            "Persistent operating counter host tests: FAIL "
            "assertions=%lu failures=%lu\n",
            (unsigned long)host_assertion_count,
            (unsigned long)host_failure_count
        );
        return 1;
    }

    (void)printf(
        "Persistent operating counter host tests: PASS assertions=%lu\n",
        (unsigned long)host_assertion_count
    );
    return 0;
}
