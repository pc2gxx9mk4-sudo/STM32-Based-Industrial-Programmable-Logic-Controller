/**
 * @file pwm_control.c
 * @brief Implements fail-safe TIM1 PWM output control.
 */

#include "pwm_control.h"

#include "fault_manager.h"
#include "system_state_machine.h"
#include "tim.h"

/**
 * @brief TIM peripheral used by the prototype PWM output.
 */
#define PWM_CONTROL_TIMER_HANDLE    htim1

/**
 * @brief Timer channel used by the prototype PWM output.
 */
#define PWM_CONTROL_TIMER_CHANNEL   TIM_CHANNEL_1

/**
 * @brief Highest accepted percentage value.
 */
#define PWM_CONTROL_MAX_PERCENT     100U

/**
 * @brief Requested duty cycle retained while output is safety-disabled.
 */
static uint8_t requested_duty_percent = 0U;

/**
 * @brief Duty cycle currently written to the timer compare register.
 */
static uint8_t applied_duty_percent = 0U;

/**
 * @brief Indicates whether the PWM peripheral started successfully.
 */
static bool pwm_ready = false;

/**
 * @brief Converts a percentage into a timer compare-register value.
 *
 * The timer period contains ARR + 1 counter counts. Integer rounding is
 * applied so the calculated duty cycle is not always truncated downward.
 *
 * @param duty_percent Duty cycle from 0 through 100 percent.
 * @return Compare-register value corresponding to the requested duty.
 */
static uint32_t PwmControl_PercentToCompare(
    uint8_t duty_percent
)
{
    const uint32_t period_counts =
        __HAL_TIM_GET_AUTORELOAD(
            &PWM_CONTROL_TIMER_HANDLE
        ) + 1U;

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

    applied_duty_percent = duty_percent;
}

/**
 * @brief Checks whether system conditions permit PWM output.
 *
 * @return true only while running with no active fault.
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

bool PwmControl_Init(void)
{
    requested_duty_percent = 0U;
    applied_duty_percent = 0U;
    pwm_ready = false;

    /*
     * Set the compare register to zero before starting the PWM channel.
     * This prevents a startup pulse from being generated.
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
    uint8_t permitted_duty_percent = 0U;

    if (!pwm_ready)
    {
        return;
    }

    if (PwmControl_OutputIsPermitted())
    {
        permitted_duty_percent =
            requested_duty_percent;
    }

    /*
     * Avoid rewriting the compare register when the required output has
     * not changed.
     */
    if (permitted_duty_percent !=
        applied_duty_percent)
    {
        PwmControl_ApplyDutyPercent(
            permitted_duty_percent
        );
    }
}

bool PwmControl_SetDutyPercent(
    uint8_t duty_percent
)
{
    if (duty_percent >
        PWM_CONTROL_MAX_PERCENT)
    {
        return false;
    }

    requested_duty_percent = duty_percent;

    return true;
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