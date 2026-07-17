/**
 * @file fault_manager.c
 * @brief Implements fault ownership and safe state-machine coordination.
 */

#include "fault_manager.h"

#include "analog_monitor.h"
#include "fault_history.h"
#include "output_control.h"
#include "safety_input.h"
#include "system_state_machine.h"

/*
 * The active fault is private to this module.
 * Other modules must use the public FaultManager interface.
 */
static FaultId active_fault = FAULT_NONE;

/**
 * @brief Checks whether the physical condition allows a fault to be cleared.
 *
 * Analog faults may be cleared only after the filtered analog measurement
 * is valid and has returned to the normal operating range. Other fault
 * types retain their existing clear behavior.
 *
 * @param fault Fault identifier being considered for clearing.
 * @return true if the fault's active condition is no longer present;
 *         otherwise false.
 */
static bool FaultManager_IsClearConditionSatisfied(
    FaultId fault
)
{
    switch (fault)
    {
        case FAULT_ANALOG_UNDERVOLTAGE:
        case FAULT_ANALOG_OVERVOLTAGE:
        case FAULT_ANALOG_MEASUREMENT_INVALID:
            return AnalogMonitor_IsInputNormal();

        case FAULT_SAFETY_INPUT:
            return !SafetyInput_IsActive();

        case FAULT_OUTPUT_CONTROL:
            return OutputControl_CanClearFault();

        case FAULT_DIAGNOSTIC_TEST:
            return true;

        case FAULT_NONE:
        default:
            return false;
    }
}

void FaultManager_Init(void)
{
    active_fault = FAULT_NONE;
}

bool FaultManager_Activate(FaultId fault)
{
    if (fault == FAULT_NONE)
    {
        return false;
    }

    if (active_fault != FAULT_NONE)
    {
        return false;
    }

    /*
     * Store the fault before requesting the safe-state transition.
     * If the transition unexpectedly fails, retain the fault rather
     * than silently discarding a critical condition.
     */
    active_fault = fault;

    if (!SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_CRITICAL_FAULT))
    {
        return false;
    }

    if (SystemStateMachine_GetState() !=
        SYSTEM_STATE_FAULT)
    {
        return false;
    }

    /*
     * History is recorded only after the fault activation and state
     * transition have both succeeded. A logging failure must not undo
     * the safety transition.
     */
    (void)FaultHistory_RecordEvent(
        active_fault,
        FAULT_HISTORY_EVENT_ACTIVATED,
        SystemStateMachine_GetState()
    );

    return true;
}

bool FaultManager_Clear(void)
{
    if (active_fault == FAULT_NONE)
    {
        return false;
    }

    /*
     * Reject the clear request while the physical condition responsible
     * for the active fault is still present.
     */
    if (!FaultManager_IsClearConditionSatisfied(
            active_fault))
    {
        return false;
    }

    /*
     * Save the identifier before active_fault is changed to FAULT_NONE.
     * The clear-history record must contain the fault that was actually
     * cleared.
     */
    const FaultId cleared_fault = active_fault;

    if (!SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_FAULT_CLEARED))
    {
        return false;
    }

    if (SystemStateMachine_GetState() !=
        SYSTEM_STATE_STANDBY)
    {
        return false;
    }

    active_fault = FAULT_NONE;

    /*
     * Record the cleared fault identifier, not FAULT_NONE.
     */
    (void)FaultHistory_RecordEvent(
        cleared_fault,
        FAULT_HISTORY_EVENT_CLEARED,
        SystemStateMachine_GetState()
    );

    return true;
}

bool FaultManager_IsActive(void)
{
    return active_fault != FAULT_NONE;
}

FaultId FaultManager_GetActiveFault(void)
{
    return active_fault;
}

const char *FaultManager_FaultToString(FaultId fault)
{
    switch (fault)
    {
        case FAULT_NONE:
            return "NONE";

        case FAULT_DIAGNOSTIC_TEST:
            return "DIAGNOSTIC_TEST";

        case FAULT_SAFETY_INPUT:
            return "SAFETY_INPUT";

        case FAULT_ANALOG_UNDERVOLTAGE:
            return "ANALOG_UNDERVOLTAGE";

        case FAULT_ANALOG_OVERVOLTAGE:
            return "ANALOG_OVERVOLTAGE";

        case FAULT_OUTPUT_CONTROL:
            return "OUTPUT_CONTROL";

        case FAULT_ANALOG_MEASUREMENT_INVALID:
            return "ANALOG_MEASUREMENT_INVALID";

        default:
            return "UNKNOWN";
    }
}
