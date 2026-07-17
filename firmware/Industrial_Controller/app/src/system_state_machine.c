/**
 * @file system_state_machine.c
 * @brief Implements safe controller state transitions.
 */

#include "system_state_machine.h"

#include "output_control.h"
#include "pwm_control.h"

/*
 * The current state is private to this module.
 * Other modules must request transitions through HandleEvent().
 */
static SystemState current_state = SYSTEM_STATE_INITIALIZING;

void SystemStateMachine_Init(void)
{
    /*
     * The controller always starts in INITIALIZING.
     * It must never enter RUNNING automatically after reset.
     */
    current_state = SYSTEM_STATE_INITIALIZING;
}

bool SystemStateMachine_HandleEvent(SystemEvent event)
{
    switch (current_state)
    {
        case SYSTEM_STATE_INITIALIZING:
            if (event == SYSTEM_EVENT_INITIALIZATION_COMPLETE)
            {
                current_state = SYSTEM_STATE_STANDBY;
                return true;
            }

            if (event == SYSTEM_EVENT_CRITICAL_FAULT)
            {
                (void)OutputControl_ForceSafeOff(
                    OUTPUT_CONTROL_SAFE_OFF_CRITICAL_FAULT
                );
                PwmControl_ForceSafeOff();
                current_state = SYSTEM_STATE_FAULT;
                return true;
            }
            break;

        case SYSTEM_STATE_STANDBY:
            if (event == SYSTEM_EVENT_RUN_REQUEST)
            {
                current_state = SYSTEM_STATE_RUNNING;
                return true;
            }

            if (event == SYSTEM_EVENT_CRITICAL_FAULT)
            {
                (void)OutputControl_ForceSafeOff(
                    OUTPUT_CONTROL_SAFE_OFF_CRITICAL_FAULT
                );
                PwmControl_ForceSafeOff();
                current_state = SYSTEM_STATE_FAULT;
                return true;
            }
            break;

        case SYSTEM_STATE_RUNNING:
            if (event == SYSTEM_EVENT_STOP_REQUEST)
            {
                (void)OutputControl_ForceSafeOff(
                    OUTPUT_CONTROL_SAFE_OFF_STOP_REQUEST
                );
                PwmControl_ForceSafeOff();
                current_state = SYSTEM_STATE_STANDBY;
                return true;
            }

            if (event == SYSTEM_EVENT_CRITICAL_FAULT)
            {
                (void)OutputControl_ForceSafeOff(
                    OUTPUT_CONTROL_SAFE_OFF_CRITICAL_FAULT
                );
                PwmControl_ForceSafeOff();
                current_state = SYSTEM_STATE_FAULT;
                return true;
            }
            break;

        case SYSTEM_STATE_FAULT:
            if (event == SYSTEM_EVENT_FAULT_CLEARED)
            {
                /*
                 * A cleared fault returns the controller to STANDBY.
                 * A new run command is still required before operation.
                 */
                current_state = SYSTEM_STATE_STANDBY;
                return true;
            }
            break;

        default:
            /*
             * This protects against an invalid or corrupted state value.
             * A future safety module may force the controller into FAULT.
             */
            break;
    }

    return false;
}

SystemState SystemStateMachine_GetState(void)
{
    return current_state;
}

const char *SystemStateMachine_StateToString(SystemState state)
{
    switch (state)
    {
        case SYSTEM_STATE_INITIALIZING:
            return "INITIALIZING";

        case SYSTEM_STATE_STANDBY:
            return "STANDBY";

        case SYSTEM_STATE_RUNNING:
            return "RUNNING";

        case SYSTEM_STATE_FAULT:
            return "FAULT";

        default:
            return "UNKNOWN";
    }
}
