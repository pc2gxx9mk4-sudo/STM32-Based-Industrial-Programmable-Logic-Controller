/**
 * @file pwm_control.c
 * @brief Implements fail-safe indexed profile PWM control with duty ramping.
 */

#include "pwm_control.h"

#include "fault_manager.h"
#include "system_state_machine.h"
#include "tim.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Highest accepted duty-cycle percentage.
 */
#define PWM_CONTROL_MAX_PERCENT        100U

/**
 * @brief Applied-duty change during one ramp step.
 */
#define PWM_CONTROL_RAMP_STEP_PERCENT  1U

/**
 * @brief Time between two non-blocking ramp steps.
 */
#define PWM_CONTROL_RAMP_INTERVAL_MS   20U

/**
 * @brief Hardware binding for one logical PWM channel.
 */
typedef struct
{
    TIM_HandleTypeDef *timer;
    uint32_t timer_channel;
} PwmControlChannelDescriptor;

/**
 * @brief Mutable runtime state for one logical PWM channel.
 */
typedef struct
{
    uint8_t requested_percent;
    uint8_t applied_percent;
    uint32_t last_ramp_update_ms;
    bool started;
} PwmControlChannelState;

/**
 * @brief Selected-board timer channel allocation.
 */
static const PwmControlChannelDescriptor channel_descriptors[
    PWM_CONTROL_CHANNEL_COUNT
] =
{
    {&htim8, TIM_CHANNEL_1},
    {&htim8, TIM_CHANNEL_2},
    {&htim8, TIM_CHANNEL_3},
    {&htim8, TIM_CHANNEL_4}
#if INDUSTRIAL_CUSTOM_BOARD
    ,{&htim1, TIM_CHANNEL_1}
    ,{&htim1, TIM_CHANNEL_2}
    ,{&htim1, TIM_CHANNEL_3}
    ,{&htim1, TIM_CHANNEL_4}
#endif
};

/**
 * @brief Per-channel requested, applied, and ramp state.
 */
static PwmControlChannelState channel_states[
    PWM_CONTROL_CHANNEL_COUNT
];

/**
 * @brief Complete-bank readiness state.
 */
static bool pwm_ready = false;

/**
 * @brief Saturating count of complete-bank initialization failures.
 */
static uint32_t initialization_failure_count = 0U;

/**
 * @brief Saturating count of invalid channel, duty, or readiness requests.
 */
static uint32_t invalid_request_count = 0U;

_Static_assert(
    PWM_CONTROL_CHANNEL_COUNT > 0U,
    "At least one PWM channel must be configured"
);

_Static_assert(
    PWM_CONTROL_CHANNEL_COUNT <= UINT8_MAX,
    "PWM channel count exceeds public index range"
);

_Static_assert(
    (sizeof(channel_descriptors) /
     sizeof(channel_descriptors[0])) ==
        PWM_CONTROL_CHANNEL_COUNT,
    "PWM descriptor count does not match public channel count"
);

_Static_assert(
    (sizeof(channel_states) /
     sizeof(channel_states[0])) ==
        PWM_CONTROL_CHANNEL_COUNT,
    "PWM state count does not match public channel count"
);

/**
 * @brief Increments one diagnostic counter without unsigned wraparound.
 *
 * @param counter Counter to increment.
 */
static void PwmControl_IncrementCounter(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < UINT32_MAX))
    {
        (*counter)++;
    }
}

/**
 * @brief Validates that every generated timer handle has an instance.
 *
 * @return true when all hardware descriptors may be accessed.
 */
static bool PwmControl_HardwareDescriptorsAreValid(void)
{
    PwmControlChannel channel;

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        const PwmControlChannelDescriptor *descriptor =
            &channel_descriptors[channel];

        if ((descriptor->timer == NULL) ||
            (descriptor->timer->Instance == NULL))
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief Converts one duty percentage into a channel timer compare value.
 *
 * @param descriptor Channel hardware descriptor.
 * @param duty_percent Duty from 0 through 100 percent.
 * @return Timer compare value for the requested duty.
 */
static uint32_t PwmControl_PercentToCompare(
    const PwmControlChannelDescriptor *descriptor,
    uint8_t duty_percent
)
{
    uint32_t period_counts;

    if ((descriptor == NULL) ||
        (descriptor->timer == NULL) ||
        (descriptor->timer->Instance == NULL))
    {
        return 0U;
    }

    period_counts =
        __HAL_TIM_GET_AUTORELOAD(
            descriptor->timer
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
 * @brief Writes one applied duty value to hardware and runtime state.
 *
 * @param channel Logical channel identifier.
 * @param duty_percent Duty from 0 through 100 percent.
 */
static void PwmControl_ApplyDutyPercent(
    PwmControlChannel channel,
    uint8_t duty_percent
)
{
    const PwmControlChannelDescriptor *descriptor =
        &channel_descriptors[channel];

    __HAL_TIM_SET_COMPARE(
        descriptor->timer,
        descriptor->timer_channel,
        PwmControl_PercentToCompare(
            descriptor,
            duty_percent
        )
    );

    channel_states[channel].applied_percent =
        duty_percent;
}

/**
 * @brief Writes zero to every configured compare register.
 */
static void PwmControl_WriteAllComparesZero(void)
{
    PwmControlChannel channel;

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        const PwmControlChannelDescriptor *descriptor =
            &channel_descriptors[channel];

        __HAL_TIM_SET_COMPARE(
            descriptor->timer,
            descriptor->timer_channel,
            0U
        );
    }
}

/**
 * @brief Stops every configured channel after a partial start failure.
 */
static void PwmControl_StopAllChannels(void)
{
    PwmControlChannel channel;

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        const PwmControlChannelDescriptor *descriptor =
            &channel_descriptors[channel];

        (void)HAL_TIM_PWM_Stop(
            descriptor->timer,
            descriptor->timer_channel
        );

        channel_states[channel].started = false;
    }
}

/**
 * @brief Resets every channel's software state to the safe baseline.
 *
 * @param current_time_ms Current HAL tick value.
 */
static void PwmControl_ResetChannelStates(
    uint32_t current_time_ms
)
{
    PwmControlChannel channel;

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        channel_states[channel].requested_percent = 0U;
        channel_states[channel].applied_percent = 0U;
        channel_states[channel].last_ramp_update_ms =
            current_time_ms;
        channel_states[channel].started = false;
    }
}

/**
 * @brief Checks whether system conditions permit physical PWM output.
 *
 * @return true only while RUNNING with no active fault.
 */
static bool PwmControl_OutputIsPermitted(void)
{
    return
        (SystemStateMachine_GetState() ==
         SYSTEM_STATE_RUNNING) &&
        !FaultManager_IsActive();
}

/**
 * @brief Calculates the next ramped duty value.
 *
 * @param current_percent Currently applied duty.
 * @param target_percent Requested target duty.
 * @param available_steps Number of elapsed ramp intervals.
 * @return Next applied duty value.
 */
static uint8_t PwmControl_CalculateNextDuty(
    uint8_t current_percent,
    uint8_t target_percent,
    uint32_t available_steps
)
{
    const uint32_t maximum_change =
        available_steps *
        PWM_CONTROL_RAMP_STEP_PERCENT;

    if (current_percent < target_percent)
    {
        const uint32_t remaining_change =
            (uint32_t)target_percent -
            (uint32_t)current_percent;

        if (maximum_change >= remaining_change)
        {
            return target_percent;
        }

        return (uint8_t)(
            (uint32_t)current_percent +
            maximum_change
        );
    }

    if (current_percent > target_percent)
    {
        const uint32_t remaining_change =
            (uint32_t)current_percent -
            (uint32_t)target_percent;

        if (maximum_change >= remaining_change)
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
    PwmControlChannel channel;
    const uint32_t current_time_ms =
        HAL_GetTick();

    if (!PwmControl_HardwareDescriptorsAreValid())
    {
        pwm_ready = false;
        PwmControl_ResetChannelStates(current_time_ms);
        PwmControl_IncrementCounter(
            &initialization_failure_count
        );

        return false;
    }

    if (pwm_ready)
    {
        PwmControl_WriteAllComparesZero();
        PwmControl_StopAllChannels();
    }

    pwm_ready = false;
    PwmControl_ResetChannelStates(current_time_ms);

    /*
     * Clear every compare before enabling any channel. This ordering prevents
     * an old CCR value from creating a startup pulse.
     */
    PwmControl_WriteAllComparesZero();

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        const PwmControlChannelDescriptor *descriptor =
            &channel_descriptors[channel];

        if (HAL_TIM_PWM_Start(
                descriptor->timer,
                descriptor->timer_channel
            ) != HAL_OK)
        {
            PwmControl_WriteAllComparesZero();
            PwmControl_StopAllChannels();
            PwmControl_IncrementCounter(
                &initialization_failure_count
            );

            return false;
        }

        channel_states[channel].started = true;
    }

    pwm_ready = true;

    return true;
}

void PwmControl_Process(void)
{
    PwmControlChannel channel;
    const uint32_t current_time_ms =
        HAL_GetTick();

    if (!pwm_ready)
    {
        return;
    }

    if (!PwmControl_OutputIsPermitted())
    {
        PwmControl_WriteAllComparesZero();

        for (channel = 0U;
             channel < PWM_CONTROL_CHANNEL_COUNT;
             channel++)
        {
            channel_states[channel].applied_percent = 0U;
            channel_states[channel].last_ramp_update_ms =
                current_time_ms;
        }

        return;
    }

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        PwmControlChannelState *state =
            &channel_states[channel];
        uint32_t elapsed_time_ms;
        uint32_t available_steps;
        uint8_t next_duty_percent;

        if (state->applied_percent ==
            state->requested_percent)
        {
            state->last_ramp_update_ms =
                current_time_ms;
            continue;
        }

        elapsed_time_ms =
            current_time_ms -
            state->last_ramp_update_ms;

        if (elapsed_time_ms <
            PWM_CONTROL_RAMP_INTERVAL_MS)
        {
            continue;
        }

        available_steps =
            elapsed_time_ms /
            PWM_CONTROL_RAMP_INTERVAL_MS;

        state->last_ramp_update_ms +=
            available_steps *
            PWM_CONTROL_RAMP_INTERVAL_MS;

        next_duty_percent =
            PwmControl_CalculateNextDuty(
                state->applied_percent,
                state->requested_percent,
                available_steps
            );

        if (next_duty_percent !=
            state->applied_percent)
        {
            PwmControl_ApplyDutyPercent(
                channel,
                next_duty_percent
            );
        }
    }
}

uint8_t PwmControl_GetChannelCount(void)
{
    return PWM_CONTROL_CHANNEL_COUNT;
}

bool PwmControl_IsChannelAvailable(
    PwmControlChannel channel
)
{
    return channel < PWM_CONTROL_CHANNEL_COUNT;
}

bool PwmControl_SetChannelDutyPercent(
    PwmControlChannel channel,
    uint8_t duty_percent
)
{
    if (!pwm_ready ||
        !PwmControl_IsChannelAvailable(channel) ||
        (duty_percent > PWM_CONTROL_MAX_PERCENT))
    {
        PwmControl_IncrementCounter(
            &invalid_request_count
        );
        return false;
    }

    channel_states[channel].requested_percent =
        duty_percent;

    return true;
}

uint8_t PwmControl_GetChannelRequestedDutyPercent(
    PwmControlChannel channel
)
{
    if (!PwmControl_IsChannelAvailable(channel))
    {
        PwmControl_IncrementCounter(
            &invalid_request_count
        );
        return 0U;
    }

    return channel_states[channel].requested_percent;
}

uint8_t PwmControl_GetChannelAppliedDutyPercent(
    PwmControlChannel channel
)
{
    if (!PwmControl_IsChannelAvailable(channel))
    {
        PwmControl_IncrementCounter(
            &invalid_request_count
        );
        return 0U;
    }

    return channel_states[channel].applied_percent;
}

bool PwmControl_SetDutyPercent(uint8_t duty_percent)
{
    return PwmControl_SetChannelDutyPercent(
        0U,
        duty_percent
    );
}

void PwmControl_ForceSafeOff(void)
{
    PwmControlChannel channel;
    const uint32_t current_time_ms =
        HAL_GetTick();

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        channel_states[channel].requested_percent = 0U;
        channel_states[channel].applied_percent = 0U;
        channel_states[channel].last_ramp_update_ms =
            current_time_ms;
    }

    if (PwmControl_HardwareDescriptorsAreValid())
    {
        PwmControl_WriteAllComparesZero();
    }
}

uint8_t PwmControl_GetRequestedDutyPercent(void)
{
    return PwmControl_GetChannelRequestedDutyPercent(0U);
}

uint8_t PwmControl_GetAppliedDutyPercent(void)
{
    return PwmControl_GetChannelAppliedDutyPercent(0U);
}

bool PwmControl_IsReady(void)
{
    return pwm_ready;
}

bool PwmControl_GetDiagnosticSnapshot(
    PwmControlDiagnosticSnapshot *snapshot
)
{
    PwmControlChannel channel;

    if (snapshot == NULL)
    {
        return false;
    }

    snapshot->ready = pwm_ready;
    snapshot->channel_count =
        PWM_CONTROL_CHANNEL_COUNT;
    snapshot->initialization_failure_count =
        initialization_failure_count;
    snapshot->invalid_request_count =
        invalid_request_count;

    for (channel = 0U;
         channel < PWM_CONTROL_CHANNEL_COUNT;
         channel++)
    {
        snapshot->requested_percent[channel] =
            channel_states[channel].requested_percent;
        snapshot->applied_percent[channel] =
            channel_states[channel].applied_percent;
    }

    return true;
}
