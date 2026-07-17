/**
 * @file fault_manager_output_host_test.c
 * @brief Host tests for output-control fault latching and clear conditions.
 */

#include "analog_monitor.h"
#include "fault_history.h"
#include "fault_manager.h"
#include "output_control.h"
#include "safety_input.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static SystemState host_state;
static bool host_output_clear_allowed;
static bool host_analog_normal;
static uint32_t host_history_count;
static FaultHistoryRecord host_last_history;
static uint32_t host_assertion_count;
static uint32_t host_failure_count;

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
        (void)printf("FAIL line %d: %s\n", line, expression);
    }
}

#define HOST_EXPECT(expression) \
    HostExpect((expression), #expression, __LINE__)

bool AnalogMonitor_IsInputNormal(void)
{
    return host_analog_normal;
}

bool SafetyInput_IsActive(void)
{
    return false;
}

bool OutputControl_CanClearFault(void)
{
    return host_output_clear_allowed;
}

bool SystemStateMachine_HandleEvent(SystemEvent event)
{
    if (event == SYSTEM_EVENT_CRITICAL_FAULT)
    {
        host_state = SYSTEM_STATE_FAULT;
        return true;
    }

    if ((event == SYSTEM_EVENT_FAULT_CLEARED) &&
        (host_state == SYSTEM_STATE_FAULT))
    {
        host_state = SYSTEM_STATE_STANDBY;
        return true;
    }

    return false;
}

SystemState SystemStateMachine_GetState(void)
{
    return host_state;
}

bool FaultHistory_RecordEvent(
    FaultId fault,
    FaultHistoryEventType event_type,
    SystemState state_after_event
)
{
    host_history_count++;
    host_last_history.fault = fault;
    host_last_history.event_type = event_type;
    host_last_history.state_after_event = state_after_event;
    return true;
}

static void HostReset(void)
{
    host_state = SYSTEM_STATE_STANDBY;
    host_output_clear_allowed = false;
    host_analog_normal = true;
    host_history_count = 0U;
    (void)memset(&host_last_history, 0, sizeof(host_last_history));
    FaultManager_Init();
}

static void TestOutputFaultRequiresVerifiedRecovery(void)
{
    HostReset();

    HOST_EXPECT(FaultManager_Activate(FAULT_OUTPUT_CONTROL));
    HOST_EXPECT(host_state == SYSTEM_STATE_FAULT);
    HOST_EXPECT(FaultManager_IsActive());
    HOST_EXPECT(
        FaultManager_GetActiveFault() == FAULT_OUTPUT_CONTROL
    );
    HOST_EXPECT(host_history_count == 1U);
    HOST_EXPECT(host_last_history.fault == FAULT_OUTPUT_CONTROL);
    HOST_EXPECT(
        host_last_history.event_type ==
        FAULT_HISTORY_EVENT_ACTIVATED
    );
    HOST_EXPECT(
        host_last_history.state_after_event == SYSTEM_STATE_FAULT
    );

    HOST_EXPECT(!FaultManager_Clear());
    HOST_EXPECT(host_state == SYSTEM_STATE_FAULT);
    HOST_EXPECT(FaultManager_IsActive());
    HOST_EXPECT(host_history_count == 1U);

    host_output_clear_allowed = true;
    HOST_EXPECT(FaultManager_Clear());
    HOST_EXPECT(host_state == SYSTEM_STATE_STANDBY);
    HOST_EXPECT(!FaultManager_IsActive());
    HOST_EXPECT(FaultManager_GetActiveFault() == FAULT_NONE);
    HOST_EXPECT(host_history_count == 2U);
    HOST_EXPECT(host_last_history.fault == FAULT_OUTPUT_CONTROL);
    HOST_EXPECT(
        host_last_history.event_type ==
        FAULT_HISTORY_EVENT_CLEARED
    );
    HOST_EXPECT(
        host_last_history.state_after_event == SYSTEM_STATE_STANDBY
    );
}

static void TestOutputFaultIdentity(void)
{
    HOST_EXPECT(
        strcmp(
            FaultManager_FaultToString(FAULT_OUTPUT_CONTROL),
            "OUTPUT_CONTROL"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            FaultManager_FaultToString((FaultId)99),
            "UNKNOWN"
        ) == 0
    );
}

static void TestAnalogMeasurementFaultRequiresRecovery(void)
{
    HostReset();
    host_analog_normal = false;

    HOST_EXPECT(FaultManager_Activate(
        FAULT_ANALOG_MEASUREMENT_INVALID
    ));
    HOST_EXPECT(host_state == SYSTEM_STATE_FAULT);
    HOST_EXPECT(!FaultManager_Clear());
    HOST_EXPECT(FaultManager_IsActive());

    host_analog_normal = true;
    HOST_EXPECT(FaultManager_Clear());
    HOST_EXPECT(host_state == SYSTEM_STATE_STANDBY);
    HOST_EXPECT(!FaultManager_IsActive());
    HOST_EXPECT(strcmp(
        FaultManager_FaultToString(
            FAULT_ANALOG_MEASUREMENT_INVALID),
        "ANALOG_MEASUREMENT_INVALID") == 0);
}

int main(void)
{
    TestOutputFaultRequiresVerifiedRecovery();
    TestOutputFaultIdentity();
    TestAnalogMeasurementFaultRequiresRecovery();

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
