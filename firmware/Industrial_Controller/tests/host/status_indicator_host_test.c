/**
 * @file status_indicator_host_test.c
 * @brief Host coverage for board-independent status and fault indications.
 */

#include "controller_hardware_profile.h"
#include "status_indicator.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t tick_ms;
static SystemState state;
static bool status_active;
static bool fault_active;
static uint32_t assertion_count;
static uint32_t failure_count;

#define EXPECT(expression) HostExpect((expression), #expression, __LINE__)

static void HostExpect(bool condition, const char *expression, int line)
{
    assertion_count++;
    if (!condition)
    {
        failure_count++;
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}

uint32_t HAL_GetTick(void)
{
    return tick_ms;
}

SystemState SystemStateMachine_GetState(void)
{
    return state;
}

void ControllerHardwareProfile_WriteStatusIndicator(bool active)
{
    status_active = active;
}

void ControllerHardwareProfile_WriteFaultIndicator(bool active)
{
    fault_active = active;
}

static void TestPatterns(void)
{
    tick_ms = 0U;
    state = SYSTEM_STATE_INITIALIZING;
    status_active = true;
    fault_active = true;
    StatusIndicator_Init();
    EXPECT(!status_active);
    EXPECT(!fault_active);
    StatusIndicator_Process();
    EXPECT(!status_active);
    tick_ms = 250U;
    StatusIndicator_Process();
    EXPECT(status_active);

    state = SYSTEM_STATE_RUNNING;
    StatusIndicator_Process();
    EXPECT(status_active);
    EXPECT(!fault_active);

    state = SYSTEM_STATE_FAULT;
    StatusIndicator_Process();
    EXPECT(!status_active);
    EXPECT(fault_active);
    tick_ms += 200U;
    StatusIndicator_Process();
    EXPECT(status_active);
    EXPECT(fault_active);
}

int main(void)
{
    TestPatterns();
    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)assertion_count,
        (unsigned long)failure_count
    );
    return failure_count == 0U ? 0 : 1;
}
