/**
 * @file output_control.h
 * @brief Controls the prototype safety-related digital output.
 */

#ifndef OUTPUT_CONTROL_H
#define OUTPUT_CONTROL_H

#include <stdbool.h>

/**
 * @brief Initializes the controlled output in its safe disabled state.
 *
 * MX_GPIO_Init() must already have configured OUTPUT_ENABLE as an
 * active-high GPIO output with a default low level.
 */
void OutputControl_Init(void);

/**
 * @brief Updates the physical output from system state and fault status.
 *
 * The output is enabled only when the controller is in its running state
 * and no fault is active. Every other condition forces the output off.
 *
 * This function shall be called repeatedly from the main application loop.
 */
void OutputControl_Process(void);

/**
 * @brief Returns the last output state commanded by this module.
 *
 * @return true if the output is enabled; otherwise false.
 */
bool OutputControl_IsEnabled(void);

#endif /* OUTPUT_CONTROL_H */
