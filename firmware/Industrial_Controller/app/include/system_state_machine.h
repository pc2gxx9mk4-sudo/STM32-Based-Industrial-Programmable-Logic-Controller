/**
 * @file system_state_machine.h
 * @brief Defines the controller operating states and valid state events.
 */

#ifndef SYSTEM_STATE_MACHINE_H
#define SYSTEM_STATE_MACHINE_H

#include <stdbool.h>

/**
 * @brief Operating states supported by the controller.
 */
typedef enum
{
    SYSTEM_STATE_INITIALIZING = 0,
    SYSTEM_STATE_STANDBY,
    SYSTEM_STATE_RUNNING,
    SYSTEM_STATE_FAULT
} SystemState;

/**
 * @brief Events that may request a system-state transition.
 */
typedef enum
{
    SYSTEM_EVENT_INITIALIZATION_COMPLETE = 0,
    SYSTEM_EVENT_RUN_REQUEST,
    SYSTEM_EVENT_STOP_REQUEST,
    SYSTEM_EVENT_CRITICAL_FAULT,
    SYSTEM_EVENT_FAULT_CLEARED
} SystemEvent;

/**
 * @brief Initializes the state machine in the safe startup state.
 */
void SystemStateMachine_Init(void);

/**
 * @brief Processes a requested state-transition event.
 *
 * @param event Event submitted to the state machine.
 * @return true if the event caused a valid transition; otherwise false.
 */
bool SystemStateMachine_HandleEvent(SystemEvent event);

/**
 * @brief Returns the controller's current operating state.
 *
 * @return Current system state.
 */
SystemState SystemStateMachine_GetState(void);

/**
 * @brief Converts a system state to a diagnostic string.
 *
 * @param state State to convert.
 * @return Constant string describing the state.
 */
const char *SystemStateMachine_StateToString(SystemState state);

#endif /* SYSTEM_STATE_MACHINE_H */
