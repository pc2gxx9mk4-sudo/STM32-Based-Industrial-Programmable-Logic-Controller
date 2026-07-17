/**
 * @file pwm_control.c
 * @brief Implements fail-safe TIM1 PWM output control with duty ramping.
 */

#include "pwm_control.h"

#include "fault_manager.h"
#include "system_state_machine.h"
#include "tim.h"

/**
 * @brief TIM peripheral used by the prototype PWM output.
 */
#define PWM_CONTROL_TIMER_HANDLE       htim1

/**
 * @brief Timer channel used by the prototype PWM output.
 */
#define PWM_CONTROL_TIMER_CHANNEL      TIM_CHANNEL_1

/**
 * @brief Highest accepted duty-cycle percentage.
 */
#define PWM_CONTROL_MAX_PERCENT        100U

/**
 * @brief Amount by which the applied duty changes during one ramp step.
 */
#define PWM_CONTROL_RAMP_STEP_PERCENT  1U

/**
 * @brief Time between two duty-cycle ramp steps.
 *
 * With a one-percent step every 20 ms, a complete 0-to-100-percent
 * transition takes approximately two seconds.
 */
#define PWM_CONTROL_RAMP_INTERVAL_MS   20U

/**
 * @brief Duty cycle requested by the application or communication layer.
 *
 * This value may be any integer from 0 through 100 percent.
 */
static uint8_t requested_duty_percent = 0U;

/**
 * @brief Duty cycle currently written to the timer compare register.
 */
static uint8_t applied_duty_percent = 0U;

/**
 * @brief Tick value used to schedule non-blocking duty-ramp updates.
 */
static uint32_t last_ramp_update_ms = 0U;

/**
 * @brief Indicates whether the PWM peripheral started successfully.
 */
static bool pwm_ready = false;

/**
 * @brief Converts a duty percentage into a timer compare value.
 *
 * The timer period contains ARR + 1 counter counts. Integer rounding is
 * applied to reduce systematic truncation error.
 *
 * A compare value equal to ARR + 1 produces a continuously active output
 * in PWM mode 1, which represents 100-percent duty cycle.
 *
 * @param duty_percent Duty cycle from 0 through 100 percent.
 *
 * @return Timer compare value corresponding to the requested duty.
 */
static uint32_t PwmControl_PercentToCompare(
    uint8_t duty_percent
)
{
    const uint32_t period_counts =
        __HAL_TIM_GET_AUTORELOAD(
            &PWM_CONTROL_TIMER_HANDLE
        ) + 1U;

    if (duty_percent == 0U)
    {
        return 0U;
    }

    if (duty_percent >=
        PWM_CONTROL_MAX_PERCENT)
    {
        return period_counts;
    }

    return (
        (period_counts *
         (uint32_t)duty_percent) +
        (PWM_CONTROL_MAX_PERCENT / 2U)
    ) / PWM_CONTROL_MAX_PERCENT;
}

/**
 * @brief Writes one duty-cycle value to the timer hardware.
 *
 * @param duty_percent Duty cycle from 0 through 100 percent.
 */
static void PwmControl_ApplyDutyPercent(
    uint8_t duty_percent
)
{
    const uint32_t compare_value =
        PwmControl_PercentToCompare(
            duty_percent
        );

    __HAL_TIM_SET_COMPARE(
        &PWM_CONTROL_TIMER_HANDLE,
        PWM_CONTROL_TIMER_CHANNEL,
        compare_value
    );

    applied_duty_percent =
        duty_percent;
}

/**
 * @brief Checks whether system conditions permit PWM output.
 *
 * PWM output is allowed only while the system is in RUNNING state and
 * no fault is active.
 *
 * @return true when PWM output is permitted; otherwise false.
 */
static bool PwmControl_OutputIsPermitted(void)
{
    const bool system_is_running =
        SystemStateMachine_GetState() ==
        SYSTEM_STATE_RUNNING;

    return (
        system_is_running &&
        !FaultManager_IsActive()
    );
}

/**
 * @brief Calculates the next ramped duty-cycle value.
 *
 * @param current_percent Currently applied duty cycle.
 * @param target_percent Requested target duty cycle.
 * @param available_steps Number of ramp steps that may be performed.
 *
 * @return Next duty-cycle value after applying the permitted ramp steps.
 */
static uint8_t PwmControl_CalculateNextDuty(
    uint8_t current_percent,
    uint8_t target_percent,
    uint32_t available_steps
)
{
    uint32_t maximum_change =
        available_steps *
        PWM_CONTROL_RAMP_STEP_PERCENT;

    if (current_percent <
        target_percent)
    {
        const uint32_t remaining_change =
            (uint32_t)target_percent -
            (uint32_t)current_percent;

        if (maximum_change >=
            remaining_change)
        {
            return target_percent;
        }

        return (uint8_t)(
            (uint32_t)current_percent +
            maximum_change
        );
    }

    if (current_percent >
        target_percent)
    {
        const uint32_t remaining_change =
            (uint32_t)current_percent -
            (uint32_t)target_percent;

        if (maximum_change >=
            remaining_change)
        {
            return target_percent;
        }

        return (uint8_t)(
            (uint32_t)current_percent -
            maximum_change
        );
    }

    return current_percent;
}

bool PwmControl_Init(void)
{
    requested_duty_percent = 0U;
    applied_duty_percent = 0U;
    last_ramp_update_ms = HAL_GetTick();
    pwm_ready = false;

    /*
     * Force the compare register to zero before enabling the timer
     * channel. This prevents an unintended startup pulse.
     */
    __HAL_TIM_SET_COMPARE(
        &PWM_CONTROL_TIMER_HANDLE,
        PWM_CONTROL_TIMER_CHANNEL,
        0U
    );

    if (HAL_TIM_PWM_Start(
            &PWM_CONTROL_TIMER_HANDLE,
            PWM_CONTROL_TIMER_CHANNEL
        ) != HAL_OK)
    {
        return false;
    }

    pwm_ready = true;

    return true;
}

void PwmControl_Process(void)
{
    uint32_t current_time_ms;
    uint32_t elapsed_time_ms;
    uint32_t available_steps;
    uint8_t next_duty_percent;

    if (!pwm_ready)
    {
        return;
    }

    current_time_ms = HAL_GetTick();

    /*
     * Safety shutdown bypasses the ramp. Any fault or transition out of
     * RUNNING forces the physical output immediately to zero percent.
     *
     * The requested value is retained, allowing the application to decide
     * whether it should resume after normal operation is restored.
     */
    if (!PwmControl_OutputIsPermitted())
    {
        if (applied_duty_percent != 0U)
        {
            PwmControl_ApplyDutyPercent(0U);
        }

        last_ramp_update_ms =
            current_time_ms;

        return;
    }

    /*
     * No hardware write is required when the requested and applied duty
     * cycles already match.
     */
    if (applied_duty_percent ==
        requested_duty_percent)
    {
        last_ramp_update_ms =
            current_time_ms;

        return;
    }

    /*
     * Unsigned subtraction keeps this elapsed-time calculation valid
     * when the HAL millisecond tick counter wraps around.
     */
    elapsed_time_ms =
        current_time_ms -
        last_ramp_update_ms;

    if (elapsed_time_ms <
        PWM_CONTROL_RAMP_INTERVAL_MS)
    {
        return;
    }

    /*
     * Calculate how many ramp intervals have elapsed. This allows the
     * output to catch up correctly if one main-loop iteration is delayed.
     */
    available_steps =
        elapsed_time_ms /
        PWM_CONTROL_RAMP_INTERVAL_MS;

    last_ramp_update_ms +=
        available_steps *
        PWM_CONTROL_RAMP_INTERVAL_MS;

    next_duty_percent =
        PwmControl_CalculateNextDuty(
            applied_duty_percent,
            requested_duty_percent,
            available_steps
        );

    if (next_duty_percent !=
        applied_duty_percent)
    {
        PwmControl_ApplyDutyPercent(
            next_duty_percent
        );
    }
}

bool PwmControl_SetDutyPercent(
    uint8_t duty_percent
)
{
    /*
     * The public API accepts every integer duty cycle from 0 through
     * 100 percent. Communication layers such as UART, CAN, Modbus, or a
     * future PC application may call this function directly.
     */
    if (duty_percent >
        PWM_CONTROL_MAX_PERCENT)
    {
        return false;
    }

    requested_duty_percent =
        duty_percent;

    return true;
}

void PwmControl_ForceSafeOff(void)
{
    requested_duty_percent = 0U;
    applied_duty_percent = 0U;
    last_ramp_update_ms = HAL_GetTick();

    if (!pwm_ready)
    {
        return;
    }

    __HAL_TIM_SET_COMPARE(
        &PWM_CONTROL_TIMER_HANDLE,
        PWM_CONTROL_TIMER_CHANNEL,
        0U
    );
}

uint8_t PwmControl_GetRequestedDutyPercent(void)
{
    return requested_duty_percent;
}

uint8_t PwmControl_GetAppliedDutyPercent(void)
{
    return applied_duty_percent;
}

bool PwmControl_IsReady(void)
{
    return pwm_ready;
}
