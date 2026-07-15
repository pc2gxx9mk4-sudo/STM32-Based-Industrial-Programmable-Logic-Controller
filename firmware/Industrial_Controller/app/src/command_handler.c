/**
 * @file command_handler.c
 * @brief Implements diagnostic console command processing.
 */

#include "command_handler.h"

#include "fault_history.h"
#include "fault_manager.h"
#include "system_state_machine.h"
#include "uart_console.h"
#include "watchdog_manager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
/**
 * @brief Prints the controller's current operating state.
 */
static void CommandHandler_PrintState(void)
{
    (void)UartConsole_Write("STATE: ");

    (void)UartConsole_Write(
        SystemStateMachine_StateToString(
            SystemStateMachine_GetState()
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Prints the currently active fault.
 */
static void CommandHandler_PrintFault(void)
{
    (void)UartConsole_Write("FAULT: ");

    (void)UartConsole_Write(
        FaultManager_FaultToString(
            FaultManager_GetActiveFault()
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Prints the supported diagnostic commands.
 */
static void CommandHandler_PrintHelp(void)
{
    (void)UartConsole_Write(
        "COMMANDS: "
        "r=run, "
        "s=standby, "
        "f=inject fault, "
        "c=clear fault, "
        "p=state, "
        "d=fault, "
        "?=help\r\n"
        "h=history, "
        "x=clear history, "
    );
}

/**
 * @brief Submits a state-machine event and reports the result.
 *
 * @param event State-transition event requested by the user.
 */
static void CommandHandler_RequestTransition(SystemEvent event)
{
    const bool transition_accepted =
        SystemStateMachine_HandleEvent(event);

    if (transition_accepted)
    {
        (void)UartConsole_Write(
            "RESULT: state transition accepted\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: state transition rejected\r\n"
        );
    }

    CommandHandler_PrintState();
}

/**
 * @brief Injects the diagnostic critical fault.
 */
static void CommandHandler_InjectFault(void)
{
    const bool fault_activated =
        FaultManager_Activate(FAULT_DIAGNOSTIC_TEST);

    if (fault_activated)
    {
        (void)UartConsole_Write(
            "RESULT: diagnostic fault activated\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: fault activation rejected\r\n"
        );
    }

    CommandHandler_PrintFault();
    CommandHandler_PrintState();
}

/**
 * @brief Requests clearing of the active fault.
 */
static void CommandHandler_ClearFault(void)
{
    const bool fault_cleared = FaultManager_Clear();

    if (fault_cleared)
    {
        (void)UartConsole_Write(
            "RESULT: fault cleared\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: fault clear rejected\r\n"
        );
    }

    CommandHandler_PrintFault();
    CommandHandler_PrintState();
}

/**
 * @brief Arms an intentional watchdog reset for hardware verification.
 */
static void CommandHandler_RequestWatchdogReset(void)
{
    const bool reset_armed =
        WatchdogManager_RequestDiagnosticReset();

    if (reset_armed)
    {
        /*
         * The controller will continue running temporarily, but the
         * watchdog will no longer be refreshed and will reset the MCU.
         */
        (void)UartConsole_Write(
            "RESULT: watchdog reset armed\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: watchdog reset request rejected\r\n"
        );
    }
}

/**
 * @brief Prints all retained fault-history records from oldest to newest.
 */
static void CommandHandler_PrintFaultHistory(void)
{
    const size_t record_count =
        FaultHistory_GetCount();

    if (record_count == 0U)
    {
        (void)UartConsole_Write(
            "HISTORY: EMPTY\r\n"
        );
        return;
    }

    (void)UartConsole_Write(
        "HISTORY: OLDEST_TO_NEWEST\r\n"
    );

    for (size_t index = 0U;
         index < record_count;
         index++)
    {
        FaultHistoryRecord record;

        /*
         * FaultHistory_GetRecord() copies one internal record into
         * this local variable through the supplied pointer.
         */
        if (!FaultHistory_GetRecord(
                index,
                &record))
        {
            (void)UartConsole_Write(
                "ERROR: history read failed\r\n"
            );
            continue;
        }

        char output_line[160];

        const int output_length = snprintf(
            output_line,
            sizeof(output_line),
            "#%lu time=%lu ms fault=%s event=%s state=%s\r\n",
            (unsigned long)record.sequence,
            (unsigned long)record.timestamp_ms,
            FaultManager_FaultToString(
                record.fault
            ),
            FaultHistory_EventTypeToString(
                record.event_type
            ),
            SystemStateMachine_StateToString(
                record.state_after_event
            )
        );

        /*
         * snprintf() returns the number of characters it wanted to
         * write. A value equal to or larger than the buffer size means
         * the output was truncated.
         */
        if ((output_length <= 0) ||
            ((size_t)output_length >=
             sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "ERROR: history formatting failed\r\n"
            );
            continue;
        }

        (void)UartConsole_Write(output_line);
    }
}

/**
 * @brief Clears all retained RAM-based fault-history records.
 */
static void CommandHandler_ClearFaultHistory(void)
{
    /*
     * CommandHandler does not access the internal records[] array.
     * It requests the operation through the FaultHistory public API.
     */
    FaultHistory_Clear();

    (void)UartConsole_Write(
        "RESULT: fault history cleared\r\n"
    );
}

void CommandHandler_Init(void)
{
    CommandHandler_PrintHelp();
    CommandHandler_PrintState();
    CommandHandler_PrintFault();
}

void CommandHandler_Process(void)
{
    uint8_t command = 0U;

    /*
     * Reading is non-blocking so command processing cannot prevent
     * other application modules from running.
     */
    if (!UartConsole_TryReadByte(&command))
    {
        return;
    }

    switch (command)
    {
        case 'r':
        case 'R':
            CommandHandler_RequestTransition(
                SYSTEM_EVENT_RUN_REQUEST
            );
            break;

        case 's':
        case 'S':
            CommandHandler_RequestTransition(
                SYSTEM_EVENT_STOP_REQUEST
            );
            break;

        case 'f':
        case 'F':
            CommandHandler_InjectFault();
            break;

        case 'c':
        case 'C':
            CommandHandler_ClearFault();
            break;

        case 'p':
        case 'P':
            CommandHandler_PrintState();
            break;

        case 'd':
        case 'D':
            CommandHandler_PrintFault();
            break;
        
        case 'h':
        case 'H':
            CommandHandler_PrintFaultHistory();
            break;

        case '?':
            CommandHandler_PrintHelp();
            break;

        case '\r':
        case '\n':
            /* Terminal line-ending characters require no action. */
            break;
            
        case 'w':
        case 'W':
            CommandHandler_RequestWatchdogReset();
            break;
        
        case 'x':
        case 'X':
            CommandHandler_ClearFaultHistory();
            break;

        default:
            (void)UartConsole_Write(
                "ERROR: unknown command\r\n"
            );
            break;
    }
}