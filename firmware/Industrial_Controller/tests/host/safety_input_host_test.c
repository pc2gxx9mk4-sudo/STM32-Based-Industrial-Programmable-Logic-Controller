/**
 * @file safety_input_host_test.c
 * @brief Host integration coverage for the current PC13 safety adapter.
 */

#include "safety_input.h"

#include "controller_hardware_profile.h"
#include "digital_input_bank.h"
#include "fault_manager.h"
#include "main.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

GPIO_TypeDef host_gpio_c;

static uint32_t host_tick_ms;
static GPIO_PinState host_safety_level;
static FaultId host_active_fault;
static uint32_t host_fault_activation_calls;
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

GPIO_PinState HAL_GPIO_ReadPin(
    GPIO_TypeDef *port,
    uint16_t pin
)
{
    HOST_EXPECT(port == SAFETY_INPUT_GPIO_Port);
    HOST_EXPECT(pin == SAFETY_INPUT_Pin);
    return host_safety_level;
}

bool FaultManager_IsActive(void)
{
    return host_active_fault != FAULT_NONE;
}

bool FaultManager_Activate(FaultId fault)
{
    host_fault_activation_calls++;

    if ((fault == FAULT_NONE) ||
        (host_active_fault != FAULT_NONE))
    {
        return false;
    }

    host_active_fault = fault;
    return true;
}

static bool HostReadDigitalInput(
    void *context,
    uint8_t channel,
    bool *level_high
)
{
    (void)context;

    if ((channel != 0U) || (level_high == NULL))
    {
        return false;
    }

    *level_high =
        HAL_GPIO_ReadPin(
            SAFETY_INPUT_GPIO_Port,
            SAFETY_INPUT_Pin
        ) == GPIO_PIN_SET;
    return true;
}

bool ControllerHardwareProfile_GetDigitalInputConfiguration(
    DigitalInputBankConfiguration *configuration
)
{
    if (configuration == NULL)
    {
        return false;
    }

    *configuration = (DigitalInputBankConfiguration)
    {
        .channel_count = 1U,
        .read = HostReadDigitalInput,
        .channels =
        {
            {
                .polarity = DIGITAL_INPUT_ACTIVE_LOW,
                .activation_debounce_ms = 30U,
                .deactivation_debounce_ms = 30U
            }
        }
    };
    return true;
}

static void HostReset(void)
{
    host_tick_ms = 0U;
    host_safety_level = GPIO_PIN_SET;
    host_active_fault = FAULT_NONE;
    host_fault_activation_calls = 0U;
}

static void TestUnavailableFailsSafe(void)
{
    HOST_EXPECT(SafetyInput_IsActive());
}

static void TestReleasedInitialization(void)
{
    DigitalInputBankSnapshot snapshot;

    HostReset();
    HOST_EXPECT(SafetyInput_Init());
    HOST_EXPECT(DigitalInputBank_IsReady());
    HOST_EXPECT(!SafetyInput_IsActive());
    HOST_EXPECT(DigitalInputBank_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.channel_count == 1U);
    HOST_EXPECT(snapshot.channels[0].sample_valid);
    HOST_EXPECT(snapshot.channels[0].raw_level_high);
    HOST_EXPECT(!snapshot.channels[0].raw_active);
    HOST_EXPECT(!snapshot.channels[0].debounced_active);
    HOST_EXPECT(host_active_fault == FAULT_NONE);
}

static void TestActivationBoundary(void)
{
    HostReset();
    HOST_EXPECT(SafetyInput_Init());

    host_safety_level = GPIO_PIN_RESET;
    SafetyInput_Process();
    host_tick_ms = 29U;
    SafetyInput_Process();
    HOST_EXPECT(!SafetyInput_IsActive());
    HOST_EXPECT(host_active_fault == FAULT_NONE);
    HOST_EXPECT(host_fault_activation_calls == 0U);

    host_tick_ms = 30U;
    SafetyInput_Process();
    HOST_EXPECT(SafetyInput_IsActive());
    HOST_EXPECT(host_active_fault == FAULT_SAFETY_INPUT);
    HOST_EXPECT(host_fault_activation_calls == 1U);

    host_tick_ms = 100U;
    SafetyInput_Process();
    HOST_EXPECT(host_fault_activation_calls == 1U);
}

static void TestBounceAndLatch(void)
{
    HostReset();
    HOST_EXPECT(SafetyInput_Init());

    host_safety_level = GPIO_PIN_RESET;
    host_tick_ms = 5U;
    SafetyInput_Process();
    host_safety_level = GPIO_PIN_SET;
    host_tick_ms = 15U;
    SafetyInput_Process();
    host_safety_level = GPIO_PIN_RESET;
    host_tick_ms = 25U;
    SafetyInput_Process();
    host_tick_ms = 54U;
    SafetyInput_Process();
    HOST_EXPECT(!SafetyInput_IsActive());
    HOST_EXPECT(host_active_fault == FAULT_NONE);

    host_tick_ms = 55U;
    SafetyInput_Process();
    HOST_EXPECT(SafetyInput_IsActive());
    HOST_EXPECT(host_active_fault == FAULT_SAFETY_INPUT);

    host_safety_level = GPIO_PIN_SET;
    host_tick_ms = 60U;
    SafetyInput_Process();
    host_tick_ms = 89U;
    SafetyInput_Process();
    HOST_EXPECT(SafetyInput_IsActive());
    host_tick_ms = 90U;
    SafetyInput_Process();
    HOST_EXPECT(!SafetyInput_IsActive());
    HOST_EXPECT(host_active_fault == FAULT_SAFETY_INPUT);
}

static void TestExistingFaultNotOverwritten(void)
{
    HostReset();
    HOST_EXPECT(SafetyInput_Init());
    host_active_fault = FAULT_ANALOG_UNDERVOLTAGE;

    host_safety_level = GPIO_PIN_RESET;
    SafetyInput_Process();
    host_tick_ms = 30U;
    SafetyInput_Process();

    HOST_EXPECT(SafetyInput_IsActive());
    HOST_EXPECT(host_active_fault == FAULT_ANALOG_UNDERVOLTAGE);
    HOST_EXPECT(host_fault_activation_calls == 0U);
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
    RunTest("released_initialization", TestReleasedInitialization);
    RunTest("activation_boundary", TestActivationBoundary);
    RunTest("bounce_and_latch", TestBounceAndLatch);
    RunTest("existing_fault_not_overwritten", TestExistingFaultNotOverwritten);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
