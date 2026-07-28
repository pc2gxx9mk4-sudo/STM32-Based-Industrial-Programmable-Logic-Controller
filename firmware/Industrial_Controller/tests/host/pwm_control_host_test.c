/**
 * @file pwm_control_host_test.c
 * @brief Host unit tests for indexed fail-safe PWM control.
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

#define HOST_TEST_TIMER_PERIOD  4199U
#define HOST_TEST_NO_FAILURE    UINT32_MAX

static TIM_TypeDef host_timer_registers;
TIM_HandleTypeDef htim8 = {.Instance = &host_timer_registers};

static uint32_t host_tick_ms;
static uint32_t host_start_failure_channel =
    HOST_TEST_NO_FAILURE;
static uint32_t host_start_call_count;
static uint32_t host_stop_call_count;
static bool host_fault_active;
static uint32_t host_output_safe_off_count;
static OutputControlSafeOffReason host_output_last_safe_off_reason;
static uint32_t host_assertion_count;
static uint32_t host_failure_count;

static void HostTest_Expect(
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
            "FAIL line %d: %s\n",
            line,
            expression
        );
    }
}

#define HOST_EXPECT(expression) \
    HostTest_Expect((expression), #expression, __LINE__)

uint32_t HAL_GetTick(void)
{
    return host_tick_ms;
}

HAL_StatusTypeDef HAL_TIM_PWM_Start(
    TIM_HandleTypeDef *timer,
    uint32_t channel
)
{
    HOST_EXPECT(timer == &htim8);
    host_start_call_count++;

    if (channel == host_start_failure_channel)
    {
        return HAL_ERROR;
    }

    return HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_PWM_Stop(
    TIM_HandleTypeDef *timer,
    uint32_t channel
)
{
    HOST_EXPECT(timer == &htim8);
    HOST_EXPECT(
        (channel == TIM_CHANNEL_1) ||
        (channel == TIM_CHANNEL_2) ||
        (channel == TIM_CHANNEL_3) ||
        (channel == TIM_CHANNEL_4)
    );
    host_stop_call_count++;
    return HAL_OK;
}

void HostTimer_SetCompare(
    TIM_HandleTypeDef *timer,
    uint32_t channel,
    uint32_t compare
)
{
    HOST_EXPECT(timer == &htim8);

    switch (channel)
    {
        case TIM_CHANNEL_1:
            timer->Instance->CCR1 = compare;
            break;

        case TIM_CHANNEL_2:
            timer->Instance->CCR2 = compare;
            break;

        case TIM_CHANNEL_3:
            timer->Instance->CCR3 = compare;
            break;

        case TIM_CHANNEL_4:
            timer->Instance->CCR4 = compare;
            break;

        default:
            HOST_EXPECT(false);
            break;
    }
}

bool FaultManager_IsActive(void)
{
    return host_fault_active;
}

bool OutputControl_ForceSafeOff(
    OutputControlSafeOffReason reason
)
{
    if (reason == OUTPUT_CONTROL_SAFE_OFF_STOP_REQUEST)
    {
        HOST_EXPECT(
            SystemStateMachine_GetState() ==
            SYSTEM_STATE_RUNNING
        );
    }
    else if (reason == OUTPUT_CONTROL_SAFE_OFF_CRITICAL_FAULT)
    {
        HOST_EXPECT(
            SystemStateMachine_GetState() !=
            SYSTEM_STATE_FAULT
        );
    }

    host_output_safe_off_count++;
    host_output_last_safe_off_reason = reason;
    return true;
}

static uint32_t HostTest_GetCompare(
    PwmControlChannel channel
)
{
    switch (channel)
    {
        case 0U:
            return host_timer_registers.CCR1;

        case 1U:
            return host_timer_registers.CCR2;

        case 2U:
            return host_timer_registers.CCR3;

        case 3U:
            return host_timer_registers.CCR4;

        default:
            HOST_EXPECT(false);
            return 0U;
    }
}

static void HostTest_ResetFakes(uint32_t initial_tick_ms)
{
    htim8.Instance = &host_timer_registers;
    (void)memset(
        &host_timer_registers,
        0,
        sizeof(host_timer_registers)
    );
    host_timer_registers.ARR =
        HOST_TEST_TIMER_PERIOD;
    host_tick_ms = initial_tick_ms;
    host_start_failure_channel =
        HOST_TEST_NO_FAILURE;
    host_start_call_count = 0U;
    host_stop_call_count = 0U;
    host_fault_active = false;
    host_output_safe_off_count = 0U;
    host_output_last_safe_off_reason =
        OUTPUT_CONTROL_SAFE_OFF_EXPLICIT;
    SystemStateMachine_Init();
}

static void HostTest_EnterRunning(void)
{
    HOST_EXPECT(
        SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_INITIALIZATION_COMPLETE
        )
    );
    HOST_EXPECT(
        SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_RUN_REQUEST
        )
    );
}

static void HostTest_InitReady(uint32_t initial_tick_ms)
{
    HostTest_ResetFakes(initial_tick_ms);
    HOST_EXPECT(PwmControl_Init());
    HOST_EXPECT(PwmControl_IsReady());
}

static void HostTest_ExpectAllSafe(void)
{
    PwmControlChannel channel;

    for (channel = 0U;
         channel < PwmControl_GetChannelCount();
         channel++)
    {
        HOST_EXPECT(
            PwmControl_GetChannelRequestedDutyPercent(
                channel
            ) == 0U
        );
        HOST_EXPECT(
            PwmControl_GetChannelAppliedDutyPercent(
                channel
            ) == 0U
        );
        HOST_EXPECT(HostTest_GetCompare(channel) == 0U);
    }
}

static void HostTest_PartialInitializationFailure(void)
{
    PwmControlDiagnosticSnapshot snapshot;

    HostTest_ResetFakes(0U);
    host_start_failure_channel = TIM_CHANNEL_3;

    HOST_EXPECT(!PwmControl_Init());
    HOST_EXPECT(!PwmControl_IsReady());
    HOST_EXPECT(host_start_call_count == 3U);
    HOST_EXPECT(host_stop_call_count == 4U);
    HostTest_ExpectAllSafe();
    HOST_EXPECT(
        !PwmControl_SetChannelDutyPercent(0U, 20U)
    );
    HOST_EXPECT(
        PwmControl_GetDiagnosticSnapshot(&snapshot)
    );
    HOST_EXPECT(snapshot.initialization_failure_count == 1U);
}

static void HostTest_InitializationAndSnapshot(void)
{
    PwmControlDiagnosticSnapshot snapshot;

    HostTest_InitReady(100U);

    HOST_EXPECT(host_start_call_count == 4U);
    HOST_EXPECT(PwmControl_GetChannelCount() == 4U);
    HOST_EXPECT(PwmControl_IsChannelAvailable(0U));
    HOST_EXPECT(PwmControl_IsChannelAvailable(3U));
    HOST_EXPECT(!PwmControl_IsChannelAvailable(4U));
    HostTest_ExpectAllSafe();
    HOST_EXPECT(
        PwmControl_GetDiagnosticSnapshot(&snapshot)
    );
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.channel_count == 4U);
    HOST_EXPECT(!PwmControl_GetDiagnosticSnapshot(NULL));
}

static void HostTest_IndependentRampAndCompatibility(void)
{
    static const uint8_t requested[4] =
        {50U, 25U, 75U, 100U};
    PwmControlChannel channel;

    HostTest_InitReady(0U);
    HostTest_EnterRunning();

    for (channel = 0U; channel < 4U; channel++)
    {
        HOST_EXPECT(
            PwmControl_SetChannelDutyPercent(
                channel,
                requested[channel]
            )
        );
    }

    host_tick_ms = 20U;
    PwmControl_Process();

    for (channel = 0U; channel < 4U; channel++)
    {
        HOST_EXPECT(
            PwmControl_GetChannelAppliedDutyPercent(
                channel
            ) == 1U
        );
        HOST_EXPECT(HostTest_GetCompare(channel) == 42U);
    }

    host_tick_ms = 2000U;
    PwmControl_Process();

    for (channel = 0U; channel < 4U; channel++)
    {
        HOST_EXPECT(
            PwmControl_GetChannelAppliedDutyPercent(
                channel
            ) == requested[channel]
        );
    }

    HOST_EXPECT(host_timer_registers.CCR1 == 2100U);
    HOST_EXPECT(host_timer_registers.CCR2 == 1050U);
    HOST_EXPECT(host_timer_registers.CCR3 == 3150U);
    HOST_EXPECT(host_timer_registers.CCR4 == 4200U);

    HOST_EXPECT(PwmControl_SetDutyPercent(33U));
    HOST_EXPECT(PwmControl_GetRequestedDutyPercent() == 33U);
    HOST_EXPECT(
        PwmControl_GetChannelRequestedDutyPercent(1U) == 25U
    );
}

static void HostTest_InvalidRequestsAreIsolated(void)
{
    PwmControlDiagnosticSnapshot before;
    PwmControlDiagnosticSnapshot after;

    HostTest_InitReady(0U);
    HOST_EXPECT(PwmControl_SetChannelDutyPercent(1U, 30U));
    HOST_EXPECT(PwmControl_GetDiagnosticSnapshot(&before));

    HOST_EXPECT(!PwmControl_SetChannelDutyPercent(4U, 20U));
    HOST_EXPECT(!PwmControl_SetChannelDutyPercent(2U, 101U));
    HOST_EXPECT(
        PwmControl_GetChannelRequestedDutyPercent(4U) == 0U
    );
    HOST_EXPECT(
        PwmControl_GetChannelAppliedDutyPercent(4U) == 0U
    );
    HOST_EXPECT(PwmControl_GetDiagnosticSnapshot(&after));

    HOST_EXPECT(after.requested_percent[0] == 0U);
    HOST_EXPECT(after.requested_percent[1] == 30U);
    HOST_EXPECT(after.requested_percent[2] == 0U);
    HOST_EXPECT(after.requested_percent[3] == 0U);
    HOST_EXPECT(
        after.invalid_request_count ==
        (before.invalid_request_count + 4U)
    );
}

static void HostTest_ImmediateSafeOffPaths(void)
{
    PwmControlChannel channel;

    HostTest_InitReady(0U);
    HostTest_EnterRunning();

    for (channel = 0U; channel < 4U; channel++)
    {
        HOST_EXPECT(
            PwmControl_SetChannelDutyPercent(channel, 50U)
        );
    }

    host_tick_ms = 1000U;
    PwmControl_Process();
    PwmControl_ForceSafeOff();
    HostTest_ExpectAllSafe();
    HOST_EXPECT(host_output_safe_off_count == 0U);

    for (channel = 0U; channel < 4U; channel++)
    {
        HOST_EXPECT(
            PwmControl_SetChannelDutyPercent(channel, 50U)
        );
    }

    host_tick_ms += 20U;
    PwmControl_Process();
    HOST_EXPECT(
        SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_STOP_REQUEST
        )
    );
    HOST_EXPECT(
        SystemStateMachine_GetState() ==
        SYSTEM_STATE_STANDBY
    );
    HOST_EXPECT(host_output_safe_off_count == 1U);
    HOST_EXPECT(
        host_output_last_safe_off_reason ==
        OUTPUT_CONTROL_SAFE_OFF_STOP_REQUEST
    );
    HostTest_ExpectAllSafe();

    HOST_EXPECT(
        SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_RUN_REQUEST
        )
    );
    HOST_EXPECT(PwmControl_SetChannelDutyPercent(2U, 60U));
    host_tick_ms += 20U;
    PwmControl_Process();
    HOST_EXPECT(
        SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_CRITICAL_FAULT
        )
    );
    HOST_EXPECT(
        SystemStateMachine_GetState() == SYSTEM_STATE_FAULT
    );
    HOST_EXPECT(host_output_safe_off_count == 2U);
    HOST_EXPECT(
        host_output_last_safe_off_reason ==
        OUTPUT_CONTROL_SAFE_OFF_CRITICAL_FAULT
    );
    HostTest_ExpectAllSafe();
}

static void HostTest_ProcessFaultDefenseRetainsTarget(void)
{
    HostTest_InitReady(0U);
    HostTest_EnterRunning();
    HOST_EXPECT(PwmControl_SetChannelDutyPercent(1U, 40U));

    host_tick_ms = 20U;
    PwmControl_Process();
    HOST_EXPECT(
        PwmControl_GetChannelAppliedDutyPercent(1U) == 1U
    );

    host_fault_active = true;
    PwmControl_Process();

    HOST_EXPECT(
        PwmControl_GetChannelRequestedDutyPercent(1U) == 40U
    );
    HOST_EXPECT(
        PwmControl_GetChannelAppliedDutyPercent(1U) == 0U
    );
    HOST_EXPECT(host_timer_registers.CCR2 == 0U);
}

static void HostTest_TickWraparound(void)
{
    HostTest_InitReady(UINT32_MAX - 10U);
    HostTest_EnterRunning();
    HOST_EXPECT(PwmControl_SetChannelDutyPercent(3U, 50U));

    host_tick_ms = 9U;
    PwmControl_Process();

    HOST_EXPECT(
        PwmControl_GetChannelAppliedDutyPercent(3U) == 1U
    );
    HOST_EXPECT(host_timer_registers.CCR4 == 42U);
}

static void HostTest_MissingTimerInstanceFailsSafe(void)
{
    HostTest_ResetFakes(0U);
    htim8.Instance = NULL;

    PwmControl_ForceSafeOff();
    HOST_EXPECT(!PwmControl_Init());
    HOST_EXPECT(!PwmControl_IsReady());

    htim8.Instance = &host_timer_registers;
}

static void HostTest_Run(
    const char *name,
    void (*test_function)(void)
)
{
    const uint32_t failure_count_before =
        host_failure_count;

    test_function();

    if (host_failure_count == failure_count_before)
    {
        (void)printf("PASS %s\n", name);
    }
    else
    {
        (void)printf("FAIL %s\n", name);
    }
}

int main(void)
{
    HostTest_Run(
        "partial initialization failure",
        HostTest_PartialInitializationFailure
    );
    HostTest_Run(
        "initialization and snapshot",
        HostTest_InitializationAndSnapshot
    );
    HostTest_Run(
        "independent ramp and compatibility",
        HostTest_IndependentRampAndCompatibility
    );
    HostTest_Run(
        "invalid request isolation",
        HostTest_InvalidRequestsAreIsolated
    );
    HostTest_Run(
        "immediate safe-off paths",
        HostTest_ImmediateSafeOffPaths
    );
    HostTest_Run(
        "process fault defense",
        HostTest_ProcessFaultDefenseRetainsTarget
    );
    HostTest_Run(
        "tick wraparound",
        HostTest_TickWraparound
    );
    HostTest_Run(
        "missing timer instance fails safe",
        HostTest_MissingTimerInstanceFailsSafe
    );

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
