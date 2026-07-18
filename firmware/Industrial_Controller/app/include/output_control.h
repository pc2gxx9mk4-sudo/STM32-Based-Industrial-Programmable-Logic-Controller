/**
 * @file output_control.h
 * @brief Adapts board outputs to the fail-safe digital output bank.
 */

#ifndef OUTPUT_CONTROL_H
#define OUTPUT_CONTROL_H

#include <stdbool.h>

/**
 * @brief System-level reasons for immediate output shutdown.
 */
typedef enum
{
    OUTPUT_CONTROL_SAFE_OFF_STOP_REQUEST = 0,
    OUTPUT_CONTROL_SAFE_OFF_CRITICAL_FAULT,
    OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE,
    OUTPUT_CONTROL_SAFE_OFF_EXPLICIT
} OutputControlSafeOffReason;

/**
 * @brief Initializes the controlled output in its safe disabled state.
 *
 * MX_GPIO_Init() must already have configured OUTPUT_ENABLE as an
 * active-high GPIO output with a default low level.
 */
bool OutputControl_Init(void);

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
 * @brief Immediately commands every controlled output to its safe state.
 *
 * @param reason System-level source of the safe-off request.
 * @return true when every required physical command succeeded; otherwise
 *         false.
 */
bool OutputControl_ForceSafeOff(
    OutputControlSafeOffReason reason
);

/**
 * @brief Reports whether the output bank is ready for normal operation.
 *
 * @return true when the bank is ready; otherwise false.
 */
bool OutputControl_IsReady(void);

/**
 * @brief Returns the last output state commanded by this module.
 *
 * @return true if the output is enabled; otherwise false.
 */
bool OutputControl_IsEnabled(void);

/**
 * @brief Checks whether an output-control fault condition has cleared.
 *
 * @return true when the bank is ready and any supported driver-fault sample is
 *         valid and inactive; otherwise false.
 */
bool OutputControl_CanClearFault(void);

#endif /* OUTPUT_CONTROL_H */
