/**
 * @file output_control_host_test.c
 * @brief Host integration coverage for the current PB5 output adapter.
 */

#include "output_control.h"

#include "controller_hardware_profile.h"
#include "digital_output_bank.h"
#include "fault_manager.h"
#include "main.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

GPIO_TypeDef host_gpio_b;

static GPIO_PinState host_output_level;
static uint32_t host_gpio_write_calls;
static bool host_fault_active;
static uint32_t host_fault_activation_calls;
static SystemState host_system_state;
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

void HAL_GPIO_WritePin(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState state
)
{
    HOST_EXPECT(port == OUTPUT_ENABLE_GPIO_Port);
    HOST_EXPECT(pin == OUTPUT_ENABLE_Pin);
    host_output_level = state;
    host_gpio_write_calls++;
}

static bool HostWriteOutput(
    void *context,
    uint8_t channel,
    bool active
)
{
    (void)context;

    if (channel != 0U)
    {
        return false;
    }

    HAL_GPIO_WritePin(
        OUTPUT_ENABLE_GPIO_Port,
        OUTPUT_ENABLE_Pin,
        active ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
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
        .channel_count = 1U,
        .write_channel = HostWriteOutput
    };
    return true;
}

bool ControllerHardwareProfile_UsesAutomaticOutputRequest(void)
{
    return true;
}

bool FaultManager_IsActive(void)
{
    return host_fault_active;
}

bool FaultManager_Activate(FaultId fault)
{
    host_fault_activation_calls++;
    HOST_EXPECT(fault == FAULT_OUTPUT_CONTROL);

    if (host_fault_active ||
        (fault == FAULT_NONE))
    {
        return false;
    }

    host_fault_active = true;
    return true;
}

SystemState SystemStateMachine_GetState(void)
{
    return host_system_state;
}

static void HostReset(void)
{
    host_output_level = GPIO_PIN_SET;
    host_gpio_write_calls = 0U;
    host_fault_active = false;
    host_fault_activation_calls = 0U;
    host_system_state = SYSTEM_STATE_STANDBY;
}

static DigitalOutputBankSnapshot HostSnapshot(void)
{
    DigitalOutputBankSnapshot snapshot = {0};

    HOST_EXPECT(DigitalOutputBank_GetSnapshot(&snapshot));
    return snapshot;
}

static void TestUnavailableFailsSafe(void)
{
    HOST_EXPECT(!OutputControl_IsReady());
    HOST_EXPECT(!OutputControl_IsEnabled());
    HOST_EXPECT(!OutputControl_CanClearFault());
}

static void TestInitializationAndStandby(void)
{
    DigitalOutputBankSnapshot snapshot;

    HostReset();
    HOST_EXPECT(OutputControl_Init());
    HOST_EXPECT(OutputControl_IsReady());
    HOST_EXPECT(!OutputControl_IsEnabled());
    HOST_EXPECT(host_output_level == GPIO_PIN_RESET);
    HOST_EXPECT(host_gpio_write_calls == 1U);

    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.channel_count == 1U);
    HOST_EXPECT(snapshot.safe_off_count == 1U);
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_INITIALIZATION
    );

    OutputControl_Process();
    HOST_EXPECT(host_gpio_write_calls == 1U);
    HOST_EXPECT(host_output_level == GPIO_PIN_RESET);
    HOST_EXPECT(host_fault_activation_calls == 0U);
    HOST_EXPECT(OutputControl_CanClearFault());
}

static void TestRunningActivation(void)
{
    DigitalOutputBankSnapshot snapshot;

    HostReset();
    HOST_EXPECT(OutputControl_Init());
    host_system_state = SYSTEM_STATE_RUNNING;

    OutputControl_Process();

    HOST_EXPECT(host_output_level == GPIO_PIN_SET);
    HOST_EXPECT(OutputControl_IsEnabled());
    HOST_EXPECT(host_gpio_write_calls == 2U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.requested[0]);
    HOST_EXPECT(snapshot.applied[0]);
    HOST_EXPECT(snapshot.activation_count[0] == 1U);
}

static void TestFaultDefense(void)
{
    DigitalOutputBankSnapshot snapshot;

    HostReset();
    HOST_EXPECT(OutputControl_Init());
    host_system_state = SYSTEM_STATE_RUNNING;
    OutputControl_Process();
    HOST_EXPECT(host_output_level == GPIO_PIN_SET);

    host_fault_active = true;
    OutputControl_Process();

    HOST_EXPECT(host_output_level == GPIO_PIN_RESET);
    HOST_EXPECT(!OutputControl_IsEnabled());
    HOST_EXPECT(host_fault_activation_calls == 0U);
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.requested[0]);
    HOST_EXPECT(!snapshot.applied[0]);
    HOST_EXPECT(snapshot.deactivation_count[0] == 1U);
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_NOT_PERMITTED
    );
}

static void TestImmediateSafeOff(void)
{
    DigitalOutputBankSnapshot snapshot;

    HostReset();
    HOST_EXPECT(OutputControl_Init());
    host_system_state = SYSTEM_STATE_RUNNING;
    OutputControl_Process();
    HOST_EXPECT(host_output_level == GPIO_PIN_SET);

    HOST_EXPECT(OutputControl_ForceSafeOff(
        OUTPUT_CONTROL_SAFE_OFF_STOP_REQUEST));

    HOST_EXPECT(host_output_level == GPIO_PIN_RESET);
    HOST_EXPECT(!OutputControl_IsEnabled());
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.requested[0]);
    HOST_EXPECT(!snapshot.applied[0]);
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_STOP_REQUEST
    );

    HOST_EXPECT(OutputControl_ForceSafeOff(
        OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE));
    snapshot = HostSnapshot();
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_MAINTENANCE
    );

    host_system_state = SYSTEM_STATE_STANDBY;
    OutputControl_Process();
    HOST_EXPECT(host_output_level == GPIO_PIN_RESET);
}

static void RunTest(
    const char *name,
    void (*test_function)(void)
)
{
    const uint32_t failures_before = host_failure_count;

    test_function();

    (void)printf(
        "%s: %s\n",
        name,
        host_failure_count == failures_before ? "PASS" : "FAIL"
    );
}

int main(void)
{
    RunTest("unavailable_fails_safe", TestUnavailableFailsSafe);
    RunTest("initialization_standby", TestInitializationAndStandby);
    RunTest("running_activation", TestRunningActivation);
    RunTest("fault_defense", TestFaultDefense);
    RunTest("immediate_safe_off", TestImmediateSafeOff);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
