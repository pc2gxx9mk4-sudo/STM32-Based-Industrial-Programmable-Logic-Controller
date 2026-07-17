/**
 * @file pwm_control.h
 * @brief Provides fail-safe PWM output control.
 */

#ifndef PWM_CONTROL_H
#define PWM_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initializes TIM8 channel 1 PWM in the safe zero-duty state.
 *
 * MX_TIM8_Init() must already have completed before this function is called.
 *
 * @return true if the PWM channel started successfully; otherwise false.
 */
bool PwmControl_Init(void);

/**
 * @brief Updates the applied PWM output according to system safety state.
 *
 * The requested duty cycle is applied only while the controller is running
 * and no fault is active. All other conditions force the output to zero.
 */
void PwmControl_Process(void);

/**
 * @brief Sets the requested PWM duty cycle.
 *
 * This function changes only the requested value. PwmControl_Process()
 * decides whether the value may be physically applied.
 *
 * @param duty_percent Requested duty cycle from 0 through 100 percent.
 * @return true if the requested value was accepted; otherwise false.
 */
bool PwmControl_SetDutyPercent(uint8_t duty_percent);

/**
 * @brief Immediately forces the PWM output and target to the safe zero state.
 *
 * This operation bypasses the normal duty ramp. It clears the requested and
 * applied duty values, writes a zero timer compare value when the PWM channel
 * is initialized, and resets the ramp timing baseline.
 *
 * The function is bounded and does not wait for PwmControl_Process().
 */
void PwmControl_ForceSafeOff(void);

/**
 * @brief Returns the currently requested PWM duty cycle.
 *
 * @return Requested duty cycle in percent.
 */
uint8_t PwmControl_GetRequestedDutyPercent(void);

/**
 * @brief Returns the duty cycle currently applied to the hardware.
 *
 * @return Applied duty cycle in percent.
 */
uint8_t PwmControl_GetAppliedDutyPercent(void);

/**
 * @brief Reports whether PWM initialization completed successfully.
 *
 * @return true if the PWM channel is initialized; otherwise false.
 */
bool PwmControl_IsReady(void);

#endif /* PWM_CONTROL_H */
