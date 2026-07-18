/**
 * @file fault_history_host_test.c
 * @brief Verifies RAM history compatibility and deferred notification.
 */

#include "fault_history.h"
#include "persistent_fault_history.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t host_tick_ms;
static bool host_queue_result;
static uint32_t host_queue_call_count;
static FaultHistoryRecord host_last_queued_record;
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

uint32_t HAL_GetTick(void)
{
    return host_tick_ms;
}

bool PersistentFaultHistory_QueueRecord(
    const FaultHistoryRecord *record
)
{
    host_queue_call_count++;
    HOST_EXPECT(record != NULL);

    if (record != NULL)
    {
        host_last_queued_record = *record;
    }

    return host_queue_result;
}

static void HostReset(void)
{
    host_tick_ms = 0U;
    host_queue_result = true;
    host_queue_call_count = 0U;
    host_last_queued_record = (FaultHistoryRecord){0};
    FaultHistory_Init();
}

static void TestInitializationAndValidation(void)
{
    FaultHistoryRecord record;

    HostReset();
    HOST_EXPECT(FaultHistory_GetCount() == 0U);
    HOST_EXPECT(!FaultHistory_GetRecord(0U, &record));
    HOST_EXPECT(!FaultHistory_GetRecord(0U, NULL));
    HOST_EXPECT(!FaultHistory_RecordEvent(
        FAULT_NONE,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT));
    HOST_EXPECT(!FaultHistory_RecordEvent(
        FAULT_SAFETY_INPUT,
        (FaultHistoryEventType)99,
        SYSTEM_STATE_FAULT));
    HOST_EXPECT(host_queue_call_count == 0U);
    HOST_EXPECT(FaultHistory_GetCount() == 0U);
}

static void TestNotificationIsolation(void)
{
    FaultHistoryRecord record;

    HostReset();
    host_tick_ms = 1234U;
    host_queue_result = false;

    HOST_EXPECT(FaultHistory_RecordEvent(
        FAULT_OUTPUT_CONTROL,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT));
    HOST_EXPECT(host_queue_call_count == 1U);
    HOST_EXPECT(FaultHistory_GetCount() == 1U);
    HOST_EXPECT(FaultHistory_GetRecord(0U, &record));
    HOST_EXPECT(record.sequence == 1U);
    HOST_EXPECT(record.timestamp_ms == 1234U);
    HOST_EXPECT(record.fault == FAULT_OUTPUT_CONTROL);
    HOST_EXPECT(record.event_type == FAULT_HISTORY_EVENT_ACTIVATED);
    HOST_EXPECT(record.state_after_event == SYSTEM_STATE_FAULT);
    HOST_EXPECT(host_last_queued_record.sequence == record.sequence);
    HOST_EXPECT(host_last_queued_record.timestamp_ms == record.timestamp_ms);
    HOST_EXPECT(host_last_queued_record.fault == record.fault);
    HOST_EXPECT(host_last_queued_record.event_type == record.event_type);
    HOST_EXPECT(host_last_queued_record.state_after_event ==
                record.state_after_event);
}

static void TestRingAndClear(void)
{
    FaultHistoryRecord record;

    HostReset();

    for (uint32_t index = 0U; index < 20U; index++)
    {
        host_tick_ms = 100U + index;
        HOST_EXPECT(FaultHistory_RecordEvent(
            FAULT_DIAGNOSTIC_TEST,
            (index & 1U) == 0U ?
                FAULT_HISTORY_EVENT_ACTIVATED :
                FAULT_HISTORY_EVENT_CLEARED,
            (index & 1U) == 0U ?
                SYSTEM_STATE_FAULT :
                SYSTEM_STATE_STANDBY));
    }

    HOST_EXPECT(FaultHistory_GetCount() == FAULT_HISTORY_CAPACITY);
    HOST_EXPECT(host_queue_call_count == 20U);
    HOST_EXPECT(FaultHistory_GetRecord(0U, &record));
    HOST_EXPECT(record.sequence == 5U);
    HOST_EXPECT(record.timestamp_ms == 104U);
    HOST_EXPECT(FaultHistory_GetRecord(15U, &record));
    HOST_EXPECT(record.sequence == 20U);
    HOST_EXPECT(record.timestamp_ms == 119U);

    const uint32_t queue_calls_before_clear = host_queue_call_count;
    FaultHistory_Clear();
    HOST_EXPECT(FaultHistory_GetCount() == 0U);
    HOST_EXPECT(host_queue_call_count == queue_calls_before_clear);

    host_tick_ms = UINT32_MAX;
    HOST_EXPECT(FaultHistory_RecordEvent(
        FAULT_ANALOG_OVERVOLTAGE,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SYSTEM_STATE_FAULT));
    HOST_EXPECT(FaultHistory_GetRecord(0U, &record));
    HOST_EXPECT(record.sequence == 21U);
    HOST_EXPECT(record.timestamp_ms == UINT32_MAX);
}

static void TestStrings(void)
{
    HOST_EXPECT(FaultHistory_EventTypeToString(
        FAULT_HISTORY_EVENT_ACTIVATED)[0] == 'A');
    HOST_EXPECT(FaultHistory_EventTypeToString(
        FAULT_HISTORY_EVENT_CLEARED)[0] == 'C');
    HOST_EXPECT(FaultHistory_EventTypeToString(
        (FaultHistoryEventType)99)[0] == 'U');
}

int main(void)
{
    TestInitializationAndValidation();
    TestNotificationIsolation();
    TestRingAndClear();
    TestStrings();

    if (host_failure_count == 0U)
    {
        (void)printf(
            "PASS fault_history_host_test assertions=%lu\n",
            (unsigned long)host_assertion_count
        );
        return 0;
    }

    (void)printf(
        "FAIL fault_history_host_test failures=%lu assertions=%lu\n",
        (unsigned long)host_failure_count,
        (unsigned long)host_assertion_count
    );
    return 1;
}
