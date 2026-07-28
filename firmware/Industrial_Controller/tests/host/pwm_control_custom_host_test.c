/**
 * @file pwm_control_custom_host_test.c
 * @brief Host coverage for the custom eight-channel TIM8/TIM1 PWM bank.
 */

#include "fault_manager.h"
#include "output_control.h"
#include "pwm_control.h"
#include "system_state_machine.h"
#include "tim.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

TIM_TypeDef host_tim8_instance;
TIM_TypeDef host_tim1_instance;
TIM_HandleTypeDef htim8 = {.Instance = &host_tim8_instance};
TIM_HandleTypeDef htim1 = {.Instance = &host_tim1_instance};

static uint32_t tick_ms;
static uint32_t start_calls;
static uint32_t stop_calls;
static uint32_t fail_start_call;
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

HAL_StatusTypeDef HAL_TIM_PWM_Start(
    TIM_HandleTypeDef *timer,
    uint32_t channel
)
{
    (void)timer;
    (void)channel;
    start_calls++;
    return start_calls == fail_start_call ? HAL_ERROR : HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_PWM_Stop(
    TIM_HandleTypeDef *timer,
    uint32_t channel
)
{
    (void)timer;
    (void)channel;
    stop_calls++;
    return HAL_OK;
}

void HostTimer_SetCompare(
    TIM_HandleTypeDef *timer,
    uint32_t channel,
    uint32_t compare
)
{
    uint32_t *register_address;
    if (channel == TIM_CHANNEL_1)
    {
        register_address = &timer->Instance->CCR1;
    }
    else if (channel == TIM_CHANNEL_2)
    {
        register_address = &timer->Instance->CCR2;
    }
    else if (channel == TIM_CHANNEL_3)
    {
        register_address = &timer->Instance->CCR3;
    }
    else
    {
        register_address = &timer->Instance->CCR4;
    }
    *register_address = compare;
}

bool FaultManager_IsActive(void)
{
    return false;
}

bool OutputControl_ForceSafeOff(OutputControlSafeOffReason reason)
{
    (void)reason;
    return true;
}

static void HostReset(void)
{
    (void)memset(&host_tim8_instance, 0, sizeof(host_tim8_instance));
    (void)memset(&host_tim1_instance, 0, sizeof(host_tim1_instance));
    host_tim8_instance.ARR = 4199U;
    host_tim1_instance.ARR = 4199U;
    htim8.Instance = &host_tim8_instance;
    htim1.Instance = &host_tim1_instance;
    tick_ms = 0U;
    start_calls = 0U;
    stop_calls = 0U;
    fail_start_call = UINT32_MAX;
    SystemStateMachine_Init();
}

static void EnterRunning(void)
{
    EXPECT(SystemStateMachine_HandleEvent(
        SYSTEM_EVENT_INITIALIZATION_COMPLETE));
    EXPECT(SystemStateMachine_HandleEvent(SYSTEM_EVENT_RUN_REQUEST));
}

static void TestEightChannelMappingAndSafeOff(void)
{
    uint8_t channel;

    HostReset();
    EXPECT(PwmControl_Init());
    EXPECT(PwmControl_GetChannelCount() == 8U);
    EXPECT(start_calls == 8U);
    EnterRunning();
    for (channel = 0U; channel < 8U; channel++)
    {
        EXPECT(PwmControl_SetChannelDutyPercent(
            channel,
            (uint8_t)((channel + 1U) * 10U)));
    }
    tick_ms = 2000U;
    PwmControl_Process();
    EXPECT(host_tim8_instance.CCR1 == 420U);
    EXPECT(host_tim8_instance.CCR4 == 1680U);
    EXPECT(host_tim1_instance.CCR1 == 2100U);
    EXPECT(host_tim1_instance.CCR4 == 3360U);
    PwmControl_ForceSafeOff();
    for (channel = 0U; channel < 8U; channel++)
    {
        EXPECT(PwmControl_GetChannelAppliedDutyPercent(channel) == 0U);
        EXPECT(PwmControl_GetChannelRequestedDutyPercent(channel) == 0U);
    }
    EXPECT(host_tim8_instance.CCR1 == 0U);
    EXPECT(host_tim1_instance.CCR4 == 0U);
}

static void TestPartialFailureStopsCompleteBank(void)
{
    HostReset();
    fail_start_call = 6U;
    EXPECT(!PwmControl_Init());
    EXPECT(!PwmControl_IsReady());
    EXPECT(start_calls == 6U);
    /* Reinitialization first stops the prior bank, then rolls back failure. */
    EXPECT(stop_calls == 16U);

    HostReset();
    htim1.Instance = NULL;
    EXPECT(!PwmControl_Init());
    EXPECT(start_calls == 0U);
}

int main(void)
{
    TestEightChannelMappingAndSafeOff();
    TestPartialFailureStopsCompleteBank();
    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)assertion_count,
        (unsigned long)failure_count
    );
    return failure_count == 0U ? 0 : 1;
}
