/**
 * @file output_control_custom_host_test.c
 * @brief Host coverage for two-channel custom-board output policy.
 */

#include "controller_hardware_profile.h"
#include "fault_manager.h"
#include "output_control.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static bool physical_outputs[2];
static bool driver_enabled;
static bool driver_fault;
static bool fault_active;
static SystemState system_state;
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

static bool HostWrite(void *context, uint8_t channel, bool active)
{
    (void)context;
    if (channel >= 2U)
    {
        return false;
    }
    physical_outputs[channel] = active;
    return true;
}

static bool HostEnable(void *context, bool enabled)
{
    (void)context;
    driver_enabled = enabled;
    return true;
}

static bool HostReadFault(void *context, bool *active)
{
    (void)context;
    if (active == NULL)
    {
        return false;
    }
    *active = driver_fault;
    return true;
}

bool ControllerHardwareProfile_GetDigitalOutputConfiguration(
    DigitalOutputBankConfiguration *configuration
)
{
    if (configuration == NULL)
    {
        return false;
    }
    *configuration = (DigitalOutputBankConfiguration)
    {
        .channel_count = 2U,
        .write_channel = HostWrite,
        .set_driver_enabled = HostEnable,
        .read_driver_fault = HostReadFault
    };
    return true;
}

bool ControllerHardwareProfile_UsesAutomaticOutputRequest(void)
{
    return false;
}

bool FaultManager_IsActive(void)
{
    return fault_active;
}

bool FaultManager_Activate(FaultId fault)
{
    EXPECT(fault == FAULT_OUTPUT_CONTROL);
    if (fault_active)
    {
        return false;
    }
    fault_active = true;
    return true;
}

SystemState SystemStateMachine_GetState(void)
{
    return system_state;
}

static void HostReset(void)
{
    physical_outputs[0] = true;
    physical_outputs[1] = true;
    driver_enabled = true;
    driver_fault = false;
    fault_active = false;
    system_state = SYSTEM_STATE_STANDBY;
    EXPECT(OutputControl_Init());
}

static void TestNoAutomaticActuationAndIndependentRequests(void)
{
    DigitalOutputBankSnapshot snapshot;

    HostReset();
    EXPECT(OutputControl_GetChannelCount() == 2U);
    EXPECT(!physical_outputs[0]);
    EXPECT(!physical_outputs[1]);
    EXPECT(!driver_enabled);
    system_state = SYSTEM_STATE_RUNNING;
    OutputControl_Process();
    EXPECT(!physical_outputs[0]);
    EXPECT(!physical_outputs[1]);
    EXPECT(!driver_enabled);

    EXPECT(OutputControl_SetChannelRequested(1U, true));
    OutputControl_Process();
    EXPECT(!physical_outputs[0]);
    EXPECT(physical_outputs[1]);
    EXPECT(driver_enabled);
    EXPECT(OutputControl_GetSnapshot(&snapshot));
    EXPECT(!snapshot.applied[0]);
    EXPECT(snapshot.applied[1]);
    EXPECT(!OutputControl_SetChannelRequested(2U, true));
}

static void TestDriverFaultAndImmediateSafeOff(void)
{
    DigitalOutputBankSnapshot snapshot;

    HostReset();
    system_state = SYSTEM_STATE_RUNNING;
    EXPECT(OutputControl_SetChannelRequested(0U, true));
    EXPECT(OutputControl_SetChannelRequested(1U, true));
    OutputControl_Process();
    EXPECT(driver_enabled);

    driver_fault = true;
    OutputControl_Process();
    EXPECT(fault_active);
    EXPECT(!driver_enabled);
    EXPECT(!physical_outputs[0]);
    EXPECT(!physical_outputs[1]);
    EXPECT(!OutputControl_CanClearFault());
    EXPECT(OutputControl_GetSnapshot(&snapshot));
    EXPECT(snapshot.driver_fault_active);

    driver_fault = false;
    system_state = SYSTEM_STATE_FAULT;
    OutputControl_Process();
    EXPECT(OutputControl_CanClearFault());
    EXPECT(OutputControl_ForceSafeOff(
        OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE));
    EXPECT(!driver_enabled);
}

int main(void)
{
    TestNoAutomaticActuationAndIndependentRequests();
    TestDriverFaultAndImmediateSafeOff();
    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)assertion_count,
        (unsigned long)failure_count
    );
    return failure_count == 0U ? 0 : 1;
}
