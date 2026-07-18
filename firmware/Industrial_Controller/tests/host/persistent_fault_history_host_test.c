/**
 * @file persistent_fault_history_host_test.c
 * @brief Host recovery and fault-injection tests for the F-RAM fault journal.
 */

#include "persistent_fault_history.h"

#include "fram_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_MEDIA_LENGTH 32768U
#define HOST_JOURNAL_BASE 0x1000U
#define HOST_SLOT_LENGTH 32U
#define HOST_COMMIT_OFFSET 28U
#define HOST_VALID_COMMIT 0xA65AC33CUL
#define HOST_MAGIC 0x544C4649UL
#define HOST_CRC_POLYNOMIAL 0xEDB88320UL

static uint8_t host_media[HOST_MEDIA_LENGTH];
static bool host_device_ready;
static uint32_t host_read_count;
static uint32_t host_write_count;
static uint32_t host_fail_read_number;
static uint32_t host_fail_write_number;
static uint32_t host_partial_write_number;
static size_t host_partial_write_length;
static uint32_t host_corrupt_read_number;
static uint16_t host_last_read_address;
static size_t host_last_read_length;
static uint16_t host_last_write_address;
static size_t host_last_write_length;
static FaultHistoryRecord host_ram_records[FAULT_HISTORY_CAPACITY];
static size_t host_ram_record_count;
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
    host_last_read_address = address;
    host_last_read_length = length;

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
    host_last_write_address = address;
    host_last_write_length = length;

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

    if ((host_partial_write_number != 0U) &&
        (host_write_count == host_partial_write_number))
    {
        const size_t prefix_length =
            host_partial_write_length < length ?
                host_partial_write_length :
                length;
        memcpy(&host_media[address], data, prefix_length);
        return false;
    }

    memcpy(&host_media[address], data, length);
    return true;
}

size_t FaultHistory_GetCount(void)
{
    return host_ram_record_count;
}

bool FaultHistory_GetRecord(
    size_t index,
    FaultHistoryRecord *record
)
{
    if ((record == NULL) || (index >= host_ram_record_count))
    {
        return false;
    }

    *record = host_ram_records[index];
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

static uint32_t HostDecodeU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static uint32_t HostCalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    uint32_t crc = 0xFFFFFFFFUL;

    for (size_t index = 0U; index < length; index++)
    {
        crc ^= data[index];

        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            crc = (crc & 1U) != 0U ?
                (crc >> 1U) ^ HOST_CRC_POLYNOMIAL :
                crc >> 1U;
        }
    }

    return crc ^ 0xFFFFFFFFUL;
}

static uint8_t *HostSlot(uint16_t slot_index)
{
    return &host_media[
        HOST_JOURNAL_BASE + ((size_t)slot_index * HOST_SLOT_LENGTH)
    ];
}

static void HostCreateRecord(
    uint16_t slot_index,
    uint32_t sequence,
    uint32_t boot_session,
    uint32_t timestamp_ms,
    uint8_t fault_code,
    uint8_t event_code,
    uint8_t state_code
)
{
    uint8_t *const slot = HostSlot(slot_index);
    memset(slot, 0, HOST_SLOT_LENGTH);
    HostEncodeU32(&slot[0], HOST_MAGIC);
    HostEncodeU16(&slot[4], 1U);
    HostEncodeU16(&slot[6], HOST_SLOT_LENGTH);
    HostEncodeU32(&slot[8], sequence);
    HostEncodeU32(&slot[12], boot_session);
    HostEncodeU32(&slot[16], timestamp_ms);
    slot[20] = fault_code;
    slot[21] = event_code;
    slot[22] = state_code;
    slot[23] = 0U;
    HostEncodeU32(&slot[24], HostCalculateCrc32(slot, 24U));
    HostEncodeU32(&slot[28], HOST_VALID_COMMIT);
}

static FaultHistoryRecord HostRecord(
    uint32_t timestamp_ms,
    FaultId fault,
    FaultHistoryEventType event_type,
    SystemState state
)
{
    FaultHistoryRecord record =
    {
        .sequence = 99U,
        .timestamp_ms = timestamp_ms,
        .fault = fault,
        .event_type = event_type,
        .state_after_event = state
    };
    return record;
}

static void HostResetMedia(void)
{
    memset(host_media, 0xFF, sizeof(host_media));
    memset(host_ram_records, 0, sizeof(host_ram_records));
    host_device_ready = true;
    host_read_count = 0U;
    host_write_count = 0U;
    host_fail_read_number = 0U;
    host_fail_write_number = 0U;
    host_partial_write_number = 0U;
    host_partial_write_length = 0U;
    host_corrupt_read_number = 0U;
    host_last_read_address = 0U;
    host_last_read_length = 0U;
    host_last_write_address = 0U;
    host_last_write_length = 0U;
    host_ram_record_count = 0U;
}

static void HostProcessAppend(void)
{
    for (uint8_t call = 0U; call < 6U; call++)
    {
        PersistentFaultHistory_Process();
    }
}

static void TestUnavailableAndEmptyRecovery(void)
{
    PersistentFaultHistorySnapshot snapshot;

    HostResetMedia();
    host_device_ready = false;
    HOST_EXPECT(!PersistentFaultHistory_Init());
    HOST_EXPECT(host_read_count == 0U);
    HOST_EXPECT(host_write_count == 0U);
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(!PersistentFaultHistory_QueueRecord(NULL));
    HOST_EXPECT(snapshot.queue_depth == 0U);

    HostResetMedia();
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(host_read_count == 112U);
    HOST_EXPECT(host_write_count == 0U);
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.scan_chunks_read == 2U);
    HOST_EXPECT(snapshot.scanned_uncommitted_records == 2U);
    HOST_EXPECT(snapshot.valid_record_count == 0U);
    HOST_EXPECT(snapshot.next_slot_index == 0U);
    HOST_EXPECT(snapshot.next_sequence == 1U);
    HOST_EXPECT(snapshot.boot_session_id == 1U);
    HOST_EXPECT(!PersistentFaultHistory_GetNewestRecord(NULL));
    HOST_EXPECT(!PersistentFaultHistory_GetSnapshot(NULL));
}

static void TestRecoveryOrderingAndConflicts(void)
{
    PersistentFaultHistorySnapshot snapshot;
    PersistentFaultHistoryRecord newest;

    HostResetMedia();
    HostCreateRecord(10U, UINT32_MAX - 1U, 4U, 100U, 2U, 1U, 3U);
    HostCreateRecord(11U, UINT32_MAX, 4U, 200U, 3U, 1U, 3U);
    HostCreateRecord(12U, 0U, 4U, 300U, 3U, 2U, 1U);
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.valid_record_count == 3U);
    HOST_EXPECT(snapshot.next_slot_index == 13U);
    HOST_EXPECT(snapshot.next_sequence == 1U);
    HOST_EXPECT(snapshot.boot_session_id == 5U);
    HOST_EXPECT(PersistentFaultHistory_GetNewestRecord(&newest));
    HOST_EXPECT(newest.sequence == 0U);
    HOST_EXPECT(newest.timestamp_ms == 300U);
    HOST_EXPECT(newest.event_type == FAULT_HISTORY_EVENT_CLEARED);
    HOST_EXPECT(newest.state_after_event == SYSTEM_STATE_STANDBY);

    HostResetMedia();
    HostCreateRecord(0U, 7U, 1U, 1U, 1U, 1U, 3U);
    HostCreateRecord(1U, 7U, 2U, 2U, 2U, 1U, 3U);
    HOST_EXPECT(!PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.recovery_conflict);
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(host_write_count == 0U);

    HostResetMedia();
    HostCreateRecord(0U, 0U, 1U, 1U, 1U, 1U, 3U);
    HostCreateRecord(1U, 0x80000000UL, 2U, 2U, 2U, 1U, 3U);
    HOST_EXPECT(!PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.recovery_conflict);

    HostResetMedia();
    HostCreateRecord(0U, 0U, 1U, 1U, 1U, 1U, 3U);
    HostCreateRecord(1U, 0x60000000UL, 1U, 2U, 1U, 1U, 3U);
    HostCreateRecord(2U, 0xC0000000UL, 1U, 3U, 1U, 1U, 3U);
    HOST_EXPECT(!PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.recovery_conflict);

    HostResetMedia();
    HostCreateRecord(
        895U,
        42U,
        UINT32_MAX,
        UINT32_MAX,
        5U,
        1U,
        3U
    );
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.next_slot_index == 0U);
    HOST_EXPECT(snapshot.next_sequence == 43U);
    HOST_EXPECT(snapshot.boot_session_id == 1U);

    FaultHistoryRecord wrapped_append = HostRecord(
        400U,
        FAULT_OUTPUT_CONTROL,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT
    );
    HOST_EXPECT(PersistentFaultHistory_QueueRecord(&wrapped_append));
    HostProcessAppend();
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[8]) == 43U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[12]) == 1U);
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.next_slot_index == 1U);
    HOST_EXPECT(snapshot.next_sequence == 44U);
}

static void TestCorruptionClassification(void)
{
    PersistentFaultHistorySnapshot snapshot;

    HostResetMedia();
    HostCreateRecord(0U, 1U, 1U, 10U, 1U, 1U, 3U);
    HostSlot(0U)[0] ^= 0x01U;
    HostCreateRecord(1U, 2U, 1U, 20U, 99U, 1U, 3U);
    HostCreateRecord(2U, 3U, 1U, 30U, 2U, 1U, 3U);
    HostSlot(2U)[24] ^= 0x01U;
    HostCreateRecord(3U, 4U, 1U, 40U, 2U, 1U, 3U);
    HostEncodeU32(&HostSlot(3U)[28], 0x005AC33CUL);

    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.valid_record_count == 0U);
    HOST_EXPECT(snapshot.scan_format_failures == 1U);
    HOST_EXPECT(snapshot.scan_semantic_failures == 1U);
    HOST_EXPECT(snapshot.scan_crc_failures == 1U);
    HOST_EXPECT(snapshot.scanned_uncommitted_records == 2U);

    for (uint8_t variant = 0U; variant < 5U; variant++)
    {
        HostResetMedia();
        HostCreateRecord(0U, 1U, 1U, 10U, 1U, 1U, 3U);

        switch (variant)
        {
            case 0U:
                HostSlot(0U)[4] = 2U;
                break;

            case 1U:
                HostSlot(0U)[6] = 31U;
                break;

            case 2U:
                memset(&HostSlot(0U)[12], 0, 4U);
                break;

            case 3U:
                HostSlot(0U)[23] = 1U;
                break;

            case 4U:
            default:
                HostSlot(0U)[21] = 2U;
                HostSlot(0U)[22] = 3U;
                HostEncodeU32(
                    &HostSlot(0U)[24],
                    HostCalculateCrc32(HostSlot(0U), 24U)
                );
                break;
        }

        HOST_EXPECT(PersistentFaultHistory_Init());
        HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
        HOST_EXPECT(snapshot.valid_record_count == 0U);

        if (variant < 4U)
        {
            HOST_EXPECT(snapshot.scan_format_failures == 1U);
        }
        else
        {
            HOST_EXPECT(snapshot.scan_semantic_failures == 1U);
        }
    }
}

static void TestBackfillQueueAndAppend(void)
{
    PersistentFaultHistorySnapshot snapshot;
    PersistentFaultHistoryRecord newest;

    HostResetMedia();
    host_ram_records[0] = HostRecord(
        10U,
        FAULT_SAFETY_INPUT,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT
    );
    host_ram_records[1] = HostRecord(
        20U,
        FAULT_SAFETY_INPUT,
        FAULT_HISTORY_EVENT_CLEARED,
        SYSTEM_STATE_STANDBY
    );
    host_ram_record_count = 2U;

    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(host_write_count == 0U);
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.queue_depth == 2U);
    HOST_EXPECT(snapshot.backfilled_records == 2U);
    HOST_EXPECT(snapshot.queued_records == 2U);
    HOST_EXPECT(PersistentFaultHistory_HasPendingWork());

    const uint32_t read_count_before_append = host_read_count;
    PersistentFaultHistory_Process();
    HOST_EXPECT(host_write_count == 0U);
    HOST_EXPECT(host_read_count == read_count_before_append);
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.phase ==
                PERSISTENT_FAULT_HISTORY_PHASE_INVALIDATE);
    PersistentFaultHistory_Process();
    HOST_EXPECT(host_write_count == 1U);
    HOST_EXPECT(host_read_count == read_count_before_append);
    PersistentFaultHistory_Process();
    HOST_EXPECT(host_write_count == 2U);
    HOST_EXPECT(host_read_count == read_count_before_append);
    PersistentFaultHistory_Process();
    HOST_EXPECT(host_write_count == 2U);
    HOST_EXPECT(host_read_count == (read_count_before_append + 1U));
    PersistentFaultHistory_Process();
    HOST_EXPECT(host_write_count == 3U);
    HOST_EXPECT(host_read_count == (read_count_before_append + 1U));
    PersistentFaultHistory_Process();
    HOST_EXPECT(host_write_count == 3U);
    HOST_EXPECT(host_read_count == 114U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[0]) == HOST_MAGIC);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[8]) == 1U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[12]) == 1U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[16]) == 10U);
    HOST_EXPECT(HostSlot(0U)[20] == 2U);
    HOST_EXPECT(HostSlot(0U)[21] == 1U);
    HOST_EXPECT(HostSlot(0U)[22] == 3U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[24]) ==
                HostCalculateCrc32(HostSlot(0U), 24U));
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[28]) == HOST_VALID_COMMIT);
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.queue_depth == 1U);
    HOST_EXPECT(snapshot.successful_appends == 1U);
    HOST_EXPECT(snapshot.next_slot_index == 1U);
    HOST_EXPECT(snapshot.next_sequence == 2U);
    HOST_EXPECT(PersistentFaultHistory_GetNewestRecord(&newest));
    HOST_EXPECT(newest.sequence == 1U);
    HOST_EXPECT(newest.timestamp_ms == 10U);

    HostProcessAppend();
    HOST_EXPECT(PersistentFaultHistory_GetNewestRecord(&newest));
    HOST_EXPECT(newest.sequence == 2U);
    HOST_EXPECT(newest.timestamp_ms == 20U);
    HOST_EXPECT(newest.event_type == FAULT_HISTORY_EVENT_CLEARED);
}

static void TestQueueValidationAndSaturation(void)
{
    PersistentFaultHistorySnapshot snapshot;

    HostResetMedia();
    HOST_EXPECT(PersistentFaultHistory_Init());

    FaultHistoryRecord invalid = HostRecord(
        1U,
        FAULT_NONE,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT
    );
    HOST_EXPECT(!PersistentFaultHistory_QueueRecord(NULL));
    HOST_EXPECT(!PersistentFaultHistory_QueueRecord(&invalid));

    for (uint8_t index = 0U;
         index < PERSISTENT_FAULT_HISTORY_QUEUE_CAPACITY;
         index++)
    {
        FaultHistoryRecord record = HostRecord(
            index,
            FAULT_DIAGNOSTIC_TEST,
            FAULT_HISTORY_EVENT_ACTIVATED,
            SYSTEM_STATE_FAULT
        );
        HOST_EXPECT(PersistentFaultHistory_QueueRecord(&record));
    }

    FaultHistoryRecord overflow = HostRecord(
        100U,
        FAULT_DIAGNOSTIC_TEST,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT
    );
    HOST_EXPECT(!PersistentFaultHistory_QueueRecord(&overflow));
    HOST_EXPECT(!PersistentFaultHistory_QueueRecord(&overflow));
    HOST_EXPECT(!PersistentFaultHistory_QueueRecord(&overflow));
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.queue_depth ==
                PERSISTENT_FAULT_HISTORY_QUEUE_CAPACITY);
    HOST_EXPECT(snapshot.queued_records == 2U);
    HOST_EXPECT(snapshot.unsupported_record_count == 2U);
    HOST_EXPECT(snapshot.queue_drop_count == 2U);
}

static void TestAppendFailuresAndRecovery(void)
{
    PersistentFaultHistorySnapshot snapshot;
    PersistentFaultHistoryRecord newest;
    FaultHistoryRecord record = HostRecord(
        77U,
        FAULT_ANALOG_UNDERVOLTAGE,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT
    );

    HostResetMedia();
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_QueueRecord(&record));
    PersistentFaultHistory_Process();
    host_fail_write_number = host_write_count + 1U;
    PersistentFaultHistory_Process();
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.failed_appends == 1U);
    HOST_EXPECT(snapshot.append_io_failures == 1U);
    HOST_EXPECT(snapshot.queue_depth == 0U);
    HOST_EXPECT(snapshot.next_slot_index == 1U);
    HOST_EXPECT(snapshot.next_sequence == 2U);

    HostResetMedia();
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_QueueRecord(&record));
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    host_corrupt_read_number = host_read_count + 1U;
    PersistentFaultHistory_Process();
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.failed_appends == 1U);
    HOST_EXPECT(snapshot.verification_failures == 1U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[28]) == 0U);

    HostResetMedia();
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_QueueRecord(&record));
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    host_fail_read_number = host_read_count + 1U;
    PersistentFaultHistory_Process();
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.failed_appends == 1U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[28]) == HOST_VALID_COMMIT);

    host_fail_read_number = 0U;
    host_read_count = 0U;
    host_write_count = 0U;
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetNewestRecord(&newest));
    HOST_EXPECT(newest.sequence == 1U);
    HOST_EXPECT(newest.timestamp_ms == 77U);
    HOST_EXPECT(host_write_count == 0U);
}

static void TestPowerCutPrefixes(void)
{
    PersistentFaultHistoryRecord newest;
    const FaultHistoryRecord record = HostRecord(
        0xFFFFFFFFUL,
        FAULT_OUTPUT_CONTROL,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT
    );

    for (size_t prefix = 0U; prefix < 4U; prefix++)
    {
        HostResetMedia();
        HOST_EXPECT(PersistentFaultHistory_Init());
        HOST_EXPECT(PersistentFaultHistory_QueueRecord(&record));
        PersistentFaultHistory_Process();
        host_partial_write_number = 1U;
        host_partial_write_length = prefix;
        PersistentFaultHistory_Process();
        host_partial_write_number = 0U;
        host_read_count = 0U;
        host_write_count = 0U;
        HOST_EXPECT(PersistentFaultHistory_Init());
        HOST_EXPECT(!PersistentFaultHistory_GetNewestRecord(&newest));
        HOST_EXPECT(host_write_count == 0U);
    }

    for (size_t prefix = 0U; prefix < 28U; prefix++)
    {
        HostResetMedia();
        HOST_EXPECT(PersistentFaultHistory_Init());
        HOST_EXPECT(PersistentFaultHistory_QueueRecord(&record));
        PersistentFaultHistory_Process();
        PersistentFaultHistory_Process();
        host_partial_write_number = 2U;
        host_partial_write_length = prefix;
        PersistentFaultHistory_Process();
        host_partial_write_number = 0U;
        host_read_count = 0U;
        host_write_count = 0U;
        HOST_EXPECT(PersistentFaultHistory_Init());
        HOST_EXPECT(!PersistentFaultHistory_GetNewestRecord(&newest));
        HOST_EXPECT(host_write_count == 0U);
    }

    for (size_t prefix = 0U; prefix <= 4U; prefix++)
    {
        HostResetMedia();
        HOST_EXPECT(PersistentFaultHistory_Init());
        HOST_EXPECT(PersistentFaultHistory_QueueRecord(&record));
        PersistentFaultHistory_Process();
        PersistentFaultHistory_Process();
        PersistentFaultHistory_Process();
        PersistentFaultHistory_Process();
        host_partial_write_number = 3U;
        host_partial_write_length = prefix;
        PersistentFaultHistory_Process();
        host_partial_write_number = 0U;
        host_read_count = 0U;
        host_write_count = 0U;
        HOST_EXPECT(PersistentFaultHistory_Init());

        if (prefix < 4U)
        {
            HOST_EXPECT(!PersistentFaultHistory_GetNewestRecord(&newest));
        }
        else
        {
            HOST_EXPECT(PersistentFaultHistory_GetNewestRecord(&newest));
            HOST_EXPECT(newest.sequence == 1U);
            HOST_EXPECT(newest.timestamp_ms == UINT32_MAX);
        }

        HOST_EXPECT(host_write_count == 0U);
    }
}

static void TestAmbiguousFailureProgress(void)
{
    PersistentFaultHistoryRecord newest;
    PersistentFaultHistorySnapshot snapshot;
    FaultHistoryRecord first = HostRecord(
        1U,
        FAULT_SAFETY_INPUT,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT
    );
    FaultHistoryRecord second = HostRecord(
        2U,
        FAULT_SAFETY_INPUT,
        FAULT_HISTORY_EVENT_CLEARED,
        SYSTEM_STATE_STANDBY
    );

    HostResetMedia();
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_QueueRecord(&first));
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    PersistentFaultHistory_Process();
    host_fail_read_number = host_read_count + 1U;
    PersistentFaultHistory_Process();
    host_fail_read_number = 0U;
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.next_sequence == 2U);
    HOST_EXPECT(snapshot.next_slot_index == 1U);

    HOST_EXPECT(PersistentFaultHistory_QueueRecord(&second));
    HostProcessAppend();
    HOST_EXPECT(HostDecodeU32(&HostSlot(0U)[8]) == 1U);
    HOST_EXPECT(HostDecodeU32(&HostSlot(1U)[8]) == 2U);

    host_read_count = 0U;
    host_write_count = 0U;
    HOST_EXPECT(PersistentFaultHistory_Init());
    HOST_EXPECT(PersistentFaultHistory_GetNewestRecord(&newest));
    HOST_EXPECT(newest.sequence == 2U);
    HOST_EXPECT(newest.timestamp_ms == 2U);
}

static void TestScanFailureAndStrings(void)
{
    PersistentFaultHistorySnapshot snapshot;

    HostResetMedia();
    host_fail_read_number = 57U;
    HOST_EXPECT(!PersistentFaultHistory_Init());
    HOST_EXPECT(host_read_count == 57U);
    HOST_EXPECT(host_write_count == 0U);
    HOST_EXPECT(PersistentFaultHistory_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.recovery_io_failures == 1U);
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(strcmp(PersistentFaultHistory_PhaseToString(
        PERSISTENT_FAULT_HISTORY_PHASE_IDLE), "IDLE") == 0);
    HOST_EXPECT(strcmp(PersistentFaultHistory_PhaseToString(
        PERSISTENT_FAULT_HISTORY_PHASE_COMMIT), "COMMIT") == 0);
    HOST_EXPECT(strcmp(PersistentFaultHistory_PhaseToString(
        (PersistentFaultHistoryPhase)99), "UNKNOWN") == 0);
}

int main(void)
{
    TestUnavailableAndEmptyRecovery();
    TestRecoveryOrderingAndConflicts();
    TestCorruptionClassification();
    TestBackfillQueueAndAppend();
    TestQueueValidationAndSaturation();
    TestAppendFailuresAndRecovery();
    TestPowerCutPrefixes();
    TestAmbiguousFailureProgress();
    TestScanFailureAndStrings();

    if (host_failure_count == 0U)
    {
        (void)printf(
            "PASS persistent_fault_history_host_test assertions=%lu\n",
            (unsigned long)host_assertion_count
        );
        return 0;
    }

    (void)printf(
        "FAIL persistent_fault_history_host_test failures=%lu assertions=%lu\n",
        (unsigned long)host_failure_count,
        (unsigned long)host_assertion_count
    );
    return 1;
}
