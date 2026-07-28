/**
 * @file pwm_control.h
 * @brief Provides fail-safe indexed PWM output control.
 */

#ifndef PWM_CONTROL_H
#define PWM_CONTROL_H

#include "controller_hardware_profile.h"

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Number of PWM channels configured for the current hardware profile.
 */
#define PWM_CONTROL_CHANNEL_COUNT \
    CONTROLLER_HARDWARE_PWM_CHANNEL_COUNT

/**
 * @brief Logical PWM channel identifier.
 */
typedef uint8_t PwmControlChannel;

/**
 * @brief Read-only diagnostic state for the PWM controller.
 */
typedef struct
{
    bool ready;
    uint8_t channel_count;
    uint32_t initialization_failure_count;
    uint32_t invalid_request_count;
    uint8_t requested_percent[PWM_CONTROL_CHANNEL_COUNT];
    uint8_t applied_percent[PWM_CONTROL_CHANNEL_COUNT];
} PwmControlDiagnosticSnapshot;

/**
 * @brief Initializes all profile PWM channels in the safe zero-duty state.
 *
 * MX_TIM8_Init() must already have completed before this function is called.
 * Every configured compare register is cleared before any channel is started.
 * A failure on one channel stops and zeros the complete bank.
 *
 * @return true if every configured PWM channel started; otherwise false.
 */
bool PwmControl_Init(void);

/**
 * @brief Updates every applied PWM output according to system safety state.
 *
 * Requested duty is physically applied only while the controller is RUNNING
 * and no fault is active. All other conditions force applied duty to zero.
 */
void PwmControl_Process(void);

/**
 * @brief Returns the configured channel count.
 *
 * @return Number of logical channels in the active hardware profile.
 */
uint8_t PwmControl_GetChannelCount(void);

/**
 * @brief Reports whether a logical channel exists in the hardware profile.
 *
 * @param channel Logical channel identifier.
 * @return true when the channel is configured; otherwise false.
 */
bool PwmControl_IsChannelAvailable(PwmControlChannel channel);

/**
 * @brief Sets one channel's requested duty cycle.
 *
 * This function changes only the selected requested value. The periodic
 * process applies the value when safety conditions permit.
 *
 * @param channel Logical channel identifier.
 * @param duty_percent Requested duty from 0 through 100 percent.
 * @return true if the request was accepted; otherwise false.
 */
bool PwmControl_SetChannelDutyPercent(
    PwmControlChannel channel,
    uint8_t duty_percent
);

/**
 * @brief Returns one channel's requested duty cycle.
 *
 * @param channel Logical channel identifier.
 * @return Requested duty, or zero for an invalid channel.
 */
uint8_t PwmControl_GetChannelRequestedDutyPercent(
    PwmControlChannel channel
);

/**
 * @brief Returns one channel's applied duty cycle.
 *
 * @param channel Logical channel identifier.
 * @return Applied duty, or zero for an invalid channel.
 */
uint8_t PwmControl_GetChannelAppliedDutyPercent(
    PwmControlChannel channel
);

/**
 * @brief Sets the protocol-1.0 compatibility channel duty cycle.
 *
 * This compatibility wrapper always addresses logical channel 0.
 *
 * @param duty_percent Requested duty from 0 through 100 percent.
 * @return true if the request was accepted; otherwise false.
 */
bool PwmControl_SetDutyPercent(uint8_t duty_percent);

/**
 * @brief Immediately forces every PWM output and target to zero.
 *
 * The operation bypasses normal ramping. It clears every requested and applied
 * value, writes zero to every configured compare register, and resets all ramp
 * timestamps in the same bounded call.
 */
void PwmControl_ForceSafeOff(void);

/**
 * @brief Returns protocol-1.0 channel 0 requested duty.
 *
 * @return Logical channel 0 requested duty in percent.
 */
uint8_t PwmControl_GetRequestedDutyPercent(void);

/**
 * @brief Returns protocol-1.0 channel 0 applied duty.
 *
 * @return Logical channel 0 applied duty in percent.
 */
uint8_t PwmControl_GetAppliedDutyPercent(void);

/**
 * @brief Reports whether the complete configured PWM bank is ready.
 *
 * @return true after every channel starts successfully; otherwise false.
 */
bool PwmControl_IsReady(void);

/**
 * @brief Copies a diagnostic snapshot of all PWM channels.
 *
 * @param snapshot Destination snapshot.
 * @return true when the destination is valid; otherwise false.
 */
bool PwmControl_GetDiagnosticSnapshot(
    PwmControlDiagnosticSnapshot *snapshot
);

#endif /* PWM_CONTROL_H */
