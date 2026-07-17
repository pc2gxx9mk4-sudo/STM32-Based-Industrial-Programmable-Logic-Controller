/**
 * @file fault_manager.h
 * @brief Owns active fault information and coordinates safe fault handling.
 */

#ifndef FAULT_MANAGER_H
#define FAULT_MANAGER_H

#include <stdbool.h>

/**
 * @brief Fault identifiers supported by the controller.
 */
typedef enum
{
    FAULT_NONE = 0,
    FAULT_DIAGNOSTIC_TEST,
    FAULT_SAFETY_INPUT,
    FAULT_ANALOG_UNDERVOLTAGE,
    FAULT_ANALOG_OVERVOLTAGE,
    FAULT_OUTPUT_CONTROL,
    FAULT_ANALOG_MEASUREMENT_INVALID
} FaultId;

/**
 * @brief Initializes the fault manager with no active fault.
 */
void FaultManager_Init(void);

/**
 * @brief Activates a critical fault.
 *
 * A successfully activated fault causes the system state machine
 * to enter SYSTEM_STATE_FAULT.
 *
 * @param fault Fault identifier to activate.
 * @return true if the fault was activated; otherwise false.
 */
bool FaultManager_Activate(FaultId fault);

/**
 * @brief Clears the currently active fault.
 *
 * After the fault is cleared, the system returns to STANDBY.
 *
 * @return true if an active fault was cleared; otherwise false.
 */
bool FaultManager_Clear(void);

/**
 * @brief Checks whether the controller currently has an active fault.
 *
 * @return true if a fault is active; otherwise false.
 */
bool FaultManager_IsActive(void);

/**
 * @brief Returns the currently active fault identifier.
 *
 * @return Active fault identifier, or FAULT_NONE if no fault is active.
 */
FaultId FaultManager_GetActiveFault(void);

/**
 * @brief Converts a fault identifier into a diagnostic string.
 *
 * @param fault Fault identifier to convert.
 * @return Constant string describing the fault.
 */
const char *FaultManager_FaultToString(FaultId fault);

#endif /* FAULT_MANAGER_H */
