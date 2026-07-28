/**
 * @file persistent_storage_scheduler_host_test.c
 * @brief Host arbitration tests for persistent storage scheduling.
 */

#include "persistent_storage_scheduler.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static bool host_fault_pending;
static bool host_counter_pending;
static bool host_nor_busy;
static bool host_staged_pending;
static uint32_t host_observe_count;
static uint32_t host_fault_process_count;
static uint32_t host_counter_process_count;
static uint32_t host_nor_process_count;
static uint32_t host_staged_process_count;
static SystemState host_observed_state;
static uint32_t host_observed_tick;
static uint32_t host_counter_process_tick;
static uint32_t host_nor_process_tick;
static uint32_t host_staged_process_tick;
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

void PersistentOperatingCounters_Observe(
    SystemState current_state,
    uint32_t now_ms
)
{
    host_observe_count++;
    host_observed_state = current_state;
    host_observed_tick = now_ms;
}

bool PersistentFaultHistory_HasPendingWork(void)
{
    return host_fault_pending;
}

void PersistentFaultHistory_Process(void)
{
    host_fault_process_count++;
}

bool PersistentOperatingCounters_HasPendingWork(void)
{
    return host_counter_pending;
}

void PersistentOperatingCounters_Process(uint32_t now_ms)
{
    host_counter_process_count++;
    host_counter_process_tick = now_ms;
}

bool NorFlashDevice_IsBusy(void)
{
    return host_nor_busy;
}

void NorFlashDevice_Process(uint32_t now_ms)
{
    host_nor_process_count++;
    host_nor_process_tick = now_ms;
}

bool StagedImageStorage_HasPendingWork(void)
{
    return host_staged_pending;
}

void StagedImageStorage_Process(uint32_t now_ms)
{
    host_staged_process_count++;
    host_staged_process_tick = now_ms;
}

static void HostReset(void)
{
    host_fault_pending = false;
    host_counter_pending = false;
    host_nor_busy = false;
    host_staged_pending = false;
    host_observe_count = 0U;
    host_fault_process_count = 0U;
    host_counter_process_count = 0U;
    host_nor_process_count = 0U;
    host_staged_process_count = 0U;
    host_observed_state = SYSTEM_STATE_INITIALIZING;
    host_observed_tick = 0U;
    host_counter_process_tick = 0U;
    host_nor_process_tick = 0U;
    host_staged_process_tick = 0U;
}

static void HostTestFaultPriority(void)
{
    HostReset();
    host_fault_pending = true;
    host_counter_pending = true;
    host_nor_busy = true;
    host_staged_pending = true;
    PersistentStorageScheduler_Process(SYSTEM_STATE_FAULT, 123U);
    HOST_EXPECT(host_observe_count == 1U);
    HOST_EXPECT(host_observed_state == SYSTEM_STATE_FAULT);
    HOST_EXPECT(host_observed_tick == 123U);
    HOST_EXPECT(host_fault_process_count == 1U);
    HOST_EXPECT(host_nor_process_count == 0U);
    HOST_EXPECT(host_staged_process_count == 0U);
    HOST_EXPECT(host_counter_process_count == 0U);
}

static void HostTestStagedPriorityOverNorAndCounter(void)
{
    HostReset();
    host_staged_pending = true;
    host_nor_busy = true;
    host_counter_pending = true;
    PersistentStorageScheduler_Process(SYSTEM_STATE_STANDBY, 234U);
    HOST_EXPECT(host_observe_count == 1U);
    HOST_EXPECT(host_fault_process_count == 0U);
    HOST_EXPECT(host_staged_process_count == 1U);
    HOST_EXPECT(host_staged_process_tick == 234U);
    HOST_EXPECT(host_nor_process_count == 0U);
    HOST_EXPECT(host_counter_process_count == 0U);
}

static void HostTestNorPriorityOverCounter(void)
{
    HostReset();
    host_nor_busy = true;
    host_counter_pending = true;
    PersistentStorageScheduler_Process(SYSTEM_STATE_STANDBY, 345U);
    HOST_EXPECT(host_observe_count == 1U);
    HOST_EXPECT(host_fault_process_count == 0U);
    HOST_EXPECT(host_nor_process_count == 1U);
    HOST_EXPECT(host_staged_process_count == 0U);
    HOST_EXPECT(host_nor_process_tick == 345U);
    HOST_EXPECT(host_counter_process_count == 0U);
}

static void HostTestCounterService(void)
{
    HostReset();
    host_counter_pending = true;
    PersistentStorageScheduler_Process(SYSTEM_STATE_STANDBY, 456U);
    HOST_EXPECT(host_observe_count == 1U);
    HOST_EXPECT(host_fault_process_count == 0U);
    HOST_EXPECT(host_nor_process_count == 0U);
    HOST_EXPECT(host_staged_process_count == 0U);
    HOST_EXPECT(host_counter_process_count == 1U);
    HOST_EXPECT(host_counter_process_tick == 456U);
}

static void HostTestIdle(void)
{
    HostReset();
    PersistentStorageScheduler_Process(SYSTEM_STATE_RUNNING, 789U);
    HOST_EXPECT(host_observe_count == 1U);
    HOST_EXPECT(host_observed_state == SYSTEM_STATE_RUNNING);
    HOST_EXPECT(host_fault_process_count == 0U);
    HOST_EXPECT(host_nor_process_count == 0U);
    HOST_EXPECT(host_staged_process_count == 0U);
    HOST_EXPECT(host_counter_process_count == 0U);
}

int main(void)
{
    HostTestFaultPriority();
    HostTestStagedPriorityOverNorAndCounter();
    HostTestNorPriorityOverCounter();
    HostTestCounterService();
    HostTestIdle();

    if (host_failure_count != 0U)
    {
        (void)printf(
            "Persistent storage scheduler host tests: FAIL "
            "assertions=%lu failures=%lu\n",
            (unsigned long)host_assertion_count,
            (unsigned long)host_failure_count
        );
        return 1;
    }

    (void)printf(
        "Persistent storage scheduler host tests: PASS assertions=%lu\n",
        (unsigned long)host_assertion_count
    );
    return 0;
}
