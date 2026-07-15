/**
 * @file fault_manager.c
 * @brief Implements fault ownership and safe state-machine coordination.
 */

#include "fault_manager.h"

#include "system_state_machine.h"

/*
 * The active fault is private to this module.
 * Other modules must use the public FaultManager interface.
 */
static FaultId active_fault = FAULT_NONE;

void FaultManager_Init(void)
{
    active_fault = FAULT_NONE;
}

bool FaultManager_Activate(FaultId fault)
{
    /*
     * FAULT_NONE represents the absence of a fault and therefore
     * cannot be activated as a real fault condition.
     */
    if (fault == FAULT_NONE)
    {
        return false;
    }

    /*
     * The first implementation supports one active fault at a time.
     * A future version may use a fault bitmask for multiple faults.
     */
    if (active_fault != FAULT_NONE)
    {
        return false;
    }

    active_fault = fault;

    /*
     * Keep the fault record active even if the state transition fails.
     * Reporting a fault while remaining conservative is safer than
     * silently returning to a normal operating condition.
     */
    if (!SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_CRITICAL_FAULT))
    {
        return false;
    }

    return SystemStateMachine_GetState() ==
           SYSTEM_STATE_FAULT;
}

bool FaultManager_Clear(void)
{
    if (active_fault == FAULT_NONE)
    {
        return false;
    }

    /*
     * Request the safe transition to STANDBY before removing the
     * active fault record. This prevents reporting a cleared fault
     * if the state-machine transition is rejected.
     */
    if (!SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_FAULT_CLEARED))
    {
        return false;
    }

    if (SystemStateMachine_GetState() != SYSTEM_STATE_STANDBY)
    {
        return false;
    }

    active_fault = FAULT_NONE;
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
            
        default:
            return "UNKNOWN";
    }
}