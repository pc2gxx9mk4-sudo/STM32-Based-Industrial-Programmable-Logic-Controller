/**
 * @file command_handler.c
 * @brief Implements diagnostic console command processing.
 */

#include "command_handler.h"

#include "analog_monitor.h"
#include "can_loopback_diagnostic.h"
#include "can_protocol_diagnostic.h"
#include "fault_history.h"
#include "fault_manager.h"
#include "pwm_control.h"
#include "system_state_machine.h"
#include "tim.h"
#include "uart_console.h"
#include "watchdog_manager.h"

#include "stm32f4xx_hal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/**
 * @brief Maximum number of decimal digits accepted by the PWM command.
 *
 * Valid values are 0 through 100, requiring no more than three digits.
 */
#define PWM_COMMAND_MAX_DIGITS  3U

/**
 * @brief Last raw loopback result already reported through UART.
 */
static CanLoopbackResult last_reported_can_loopback_result =
    CAN_LOOPBACK_RESULT_NOT_RUN;

/**
 * @brief Last protocol diagnostic result already reported through UART.
 */
static CanProtocolDiagnosticResult
last_reported_can_protocol_diagnostic_result =
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN;

/**
 * @brief Indicates that the command handler is receiving a uNN PWM command.
 */
static bool pwm_value_entry_active = false;

/**
 * @brief Indicates that the current PWM command contains invalid input.
 */
static bool pwm_value_entry_invalid = false;

/**
 * @brief Number of decimal digits received for the current PWM command.
 */
static uint8_t pwm_value_digit_count = 0U;

/**
 * @brief Numeric value accumulated from the current PWM command.
 */
static uint16_t pwm_value_accumulator = 0U;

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
        "w=watchdog reset, "
        "k=CAN raw loopback test, "
        "g=CAN protocol integration test, "
        "a=analog measurement\r\n"
        "0/1/2/3/4=PWM 0/25/50/75/100%, "
        "u0..u100+Enter=arbitrary PWM duty, "
        "v=PWM status\r\n"
    );
}

/**
 * @brief Submits a state-machine event and reports the result.
 *
 * @param event State-transition event requested by the user.
 */
static void CommandHandler_RequestTransition(
    SystemEvent event
)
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
        FaultManager_Activate(
            FAULT_DIAGNOSTIC_TEST
        );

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
    const bool fault_cleared =
        FaultManager_Clear();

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
        char output_line[160];

        if (!FaultHistory_GetRecord(
                index,
                &record))
        {
            (void)UartConsole_Write(
                "ERROR: history read failed\r\n"
            );

            continue;
        }

        const int output_length = snprintf(
            output_line,
            sizeof(output_line),
            "#%lu time=%lu ms fault=%s "
            "event=%s state=%s\r\n",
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
    FaultHistory_Clear();

    (void)UartConsole_Write(
        "RESULT: fault history cleared\r\n"
    );
}

/**
 * @brief Prints the latest analog input measurement.
 */
static void CommandHandler_PrintAnalogMeasurement(void)
{
    AnalogMonitorSnapshot snapshot;
    char output_line[160];

    if (!AnalogMonitor_GetSnapshot(&snapshot))
    {
        (void)UartConsole_Write(
            "ERROR: analog snapshot unavailable\r\n"
        );

        return;
    }

    const int output_length = snprintf(
        output_line,
        sizeof(output_line),
        "ANALOG: raw=%u filtered=%u "
        "voltage=%lu mV status=%s valid=%s\r\n",
        (unsigned int)snapshot.latest_raw,
        (unsigned int)snapshot.filtered_raw,
        (unsigned long)snapshot.voltage_mv,
        AnalogMonitor_RangeStatusToString(
            snapshot.range_status
        ),
        snapshot.measurement_valid ?
            "YES" :
            "NO"
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: analog formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Starts one non-blocking raw CAN internal-loopback diagnostic.
 */
static void CommandHandler_StartCanLoopbackTest(void)
{
    const CanLoopbackStartResult start_result =
        CanLoopbackDiagnostic_Start();

    if (start_result ==
        CAN_LOOPBACK_START_STARTED)
    {
        last_reported_can_loopback_result =
            CAN_LOOPBACK_RESULT_PENDING;

        (void)UartConsole_Write(
            "CAN_TEST: SENT\r\n"
        );

        return;
    }

    if (start_result ==
        CAN_LOOPBACK_START_SEND_FAILED)
    {
        last_reported_can_loopback_result =
            CAN_LOOPBACK_RESULT_SEND_FAILED;
    }

    (void)UartConsole_Write("CAN_TEST: ");

    (void)UartConsole_Write(
        CanLoopbackDiagnostic_StartResultToString(
            start_result
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Reports a newly completed raw CAN loopback result.
 */
static void CommandHandler_ReportCanLoopbackResult(void)
{
    CanLoopbackDiagnosticSnapshot snapshot;
    char output_line[120];

    if (!CanLoopbackDiagnostic_GetSnapshot(
            &snapshot))
    {
        return;
    }

    if (!snapshot.initialized ||
        (snapshot.result ==
         CAN_LOOPBACK_RESULT_NOT_RUN) ||
        (snapshot.result ==
         CAN_LOOPBACK_RESULT_PENDING) ||
        (snapshot.result ==
         last_reported_can_loopback_result))
    {
        return;
    }

    last_reported_can_loopback_result =
        snapshot.result;

    const int output_length = snprintf(
        output_line,
        sizeof(output_line),
        "CAN_TEST: %s duration=%lu ms\r\n",
        CanLoopbackDiagnostic_ResultToString(
            snapshot.result
        ),
        (unsigned long)snapshot.last_duration_ms
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_TEST: RESULT FORMAT ERROR\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Starts the complete safe CAN protocol integration diagnostic.
 */
static void CommandHandler_StartCanProtocolDiagnostic(void)
{
    const CanProtocolDiagnosticStartResult start_result =
        CanProtocolDiagnostic_Start();

    if (start_result ==
        CAN_PROTOCOL_DIAGNOSTIC_START_STARTED)
    {
        CanProtocolDiagnosticSnapshot snapshot;
        char output_line[80];

        last_reported_can_protocol_diagnostic_result =
            CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING;

        if (!CanProtocolDiagnostic_GetSnapshot(
                &snapshot))
        {
            (void)UartConsole_Write(
                "CAN_PROTOCOL_TEST: STARTED tests=UNAVAILABLE\r\n"
            );

            return;
        }

        const int output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_PROTOCOL_TEST: STARTED tests=%u\r\n",
            (unsigned int)snapshot.total_test_count
        );

        if ((output_length <= 0) ||
            ((size_t)output_length >=
             sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "CAN_PROTOCOL_TEST: START FORMAT ERROR\r\n"
            );

            return;
        }

        (void)UartConsole_Write(output_line);

        return;
    }

    (void)UartConsole_Write(
        "CAN_PROTOCOL_TEST: "
    );

    (void)UartConsole_Write(
        CanProtocolDiagnostic_StartResultToString(
            start_result
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Reports a newly completed CAN protocol diagnostic result.
 */
static void CommandHandler_ReportCanProtocolDiagnosticResult(void)
{
    CanProtocolDiagnosticSnapshot snapshot;
    char output_line[220];
    int output_length;

    if (!CanProtocolDiagnostic_GetSnapshot(
            &snapshot))
    {
        return;
    }

    if (!snapshot.initialized ||
        (snapshot.result ==
         CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN) ||
        (snapshot.result ==
         CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING) ||
        (snapshot.result ==
         last_reported_can_protocol_diagnostic_result))
    {
        return;
    }

    last_reported_can_protocol_diagnostic_result =
        snapshot.result;

    if (snapshot.result ==
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_PASSED)
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_PROTOCOL_TEST: PASS tests=%u/%u "
            "duration=%lu ms\r\n",
            (unsigned int)snapshot.completed_test_count,
            (unsigned int)snapshot.total_test_count,
            (unsigned long)snapshot.last_duration_ms
        );
    }
    else
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_PROTOCOL_TEST: %s test=%s "
            "completed=%u/%u expected=0x%02X "
            "actual=0x%02X duration=%lu ms\r\n",
            CanProtocolDiagnostic_ResultToString(
                snapshot.result
            ),
            CanProtocolDiagnostic_TestToString(
                snapshot.failed_test
            ),
            (unsigned int)snapshot.completed_test_count,
            (unsigned int)snapshot.total_test_count,
            (unsigned int)snapshot.expected_result_code,
            (unsigned int)snapshot.actual_result_code,
            (unsigned long)snapshot.last_duration_ms
        );
    }

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_PROTOCOL_TEST: RESULT FORMAT ERROR\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Prints PWM software state and TIM1 hardware diagnostics.
 */
static void CommandHandler_PrintPwmStatus(void)
{
    char output_line[220];

    const bool counter_enabled =
        (TIM1->CR1 &
         TIM_CR1_CEN) != 0U;

    const bool channel_enabled =
        (TIM1->CCER &
         TIM_CCER_CC1E) != 0U;

    const bool main_output_enabled =
        (TIM1->BDTR &
         TIM_BDTR_MOE) != 0U;

    const uint32_t pa8_mode =
        (GPIOA->MODER >> 16U) &
        0x3U;

    const uint32_t pa8_alternate_function =
        GPIOA->AFR[1] &
        0xFU;

    int output_length = snprintf(
        output_line,
        sizeof(output_line),
        "PWM: ready=%s requested=%u%% "
        "applied=%u%%\r\n",
        PwmControl_IsReady() ?
            "YES" :
            "NO",
        (unsigned int)
            PwmControl_GetRequestedDutyPercent(),
        (unsigned int)
            PwmControl_GetAppliedDutyPercent()
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: PWM formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "TIM1: CNT=%lu ARR=%lu CCR1=%lu "
        "CEN=%u CC1E=%u MOE=%u "
        "PA8_MODE=%lu PA8_AF=%lu\r\n",
        (unsigned long)TIM1->CNT,
        (unsigned long)TIM1->ARR,
        (unsigned long)TIM1->CCR1,
        counter_enabled ? 1U : 0U,
        channel_enabled ? 1U : 0U,
        main_output_enabled ? 1U : 0U,
        (unsigned long)pa8_mode,
        (unsigned long)
            pa8_alternate_function
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: TIM1 formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Sets one PWM duty-cycle target.
 *
 * @param duty_percent Requested duty cycle from 0 through 100 percent.
 */
static void CommandHandler_SetPwmDuty(
    uint8_t duty_percent
)
{
    if (!PwmControl_SetDutyPercent(
            duty_percent))
    {
        (void)UartConsole_Write(
            "RESULT: PWM duty rejected\r\n"
        );

        return;
    }

    (void)UartConsole_Write(
        "RESULT: PWM duty accepted\r\n"
    );

    CommandHandler_PrintPwmStatus();
}

/**
 * @brief Clears the temporary parser state for a uNN PWM command.
 */
static void CommandHandler_ResetPwmValueEntry(void)
{
    pwm_value_entry_active = false;
    pwm_value_entry_invalid = false;
    pwm_value_digit_count = 0U;
    pwm_value_accumulator = 0U;
}

/**
 * @brief Starts receiving an arbitrary PWM duty-cycle command.
 */
static void CommandHandler_BeginPwmValueEntry(void)
{
    CommandHandler_ResetPwmValueEntry();

    pwm_value_entry_active = true;
}

/**
 * @brief Completes and validates an arbitrary PWM duty-cycle command.
 */
static void CommandHandler_FinishPwmValueEntry(void)
{
    if (pwm_value_digit_count == 0U)
    {
        (void)UartConsole_Write(
            "ERROR: PWM duty value missing\r\n"
        );

        CommandHandler_ResetPwmValueEntry();

        return;
    }

    if (pwm_value_entry_invalid ||
        (pwm_value_accumulator > 100U))
    {
        (void)UartConsole_Write(
            "ERROR: PWM duty must be 0 through 100\r\n"
        );

        CommandHandler_ResetPwmValueEntry();

        return;
    }

    CommandHandler_SetPwmDuty(
        (uint8_t)pwm_value_accumulator
    );

    CommandHandler_ResetPwmValueEntry();
}

/**
 * @brief Processes one byte belonging to a uNN PWM command.
 *
 * @param command Current UART byte.
 */
static void CommandHandler_ProcessPwmValueByte(
    uint8_t command
)
{
    if ((command == '\r') ||
        (command == '\n'))
    {
        CommandHandler_FinishPwmValueEntry();

        return;
    }

    if ((command == 0x08U) ||
        (command == 0x7FU))
    {
        if (!pwm_value_entry_invalid &&
            (pwm_value_digit_count > 0U))
        {
            pwm_value_accumulator /= 10U;
            pwm_value_digit_count--;
        }

        return;
    }

    if ((command < (uint8_t)'0') ||
        (command > (uint8_t)'9'))
    {
        pwm_value_entry_invalid = true;

        return;
    }

    if (pwm_value_digit_count >=
        PWM_COMMAND_MAX_DIGITS)
    {
        pwm_value_entry_invalid = true;

        return;
    }

    pwm_value_accumulator =
        (uint16_t)(
            (pwm_value_accumulator * 10U) +
            (uint16_t)(
                command -
                (uint8_t)'0'
            )
        );

    pwm_value_digit_count++;

    if (pwm_value_accumulator > 100U)
    {
        pwm_value_entry_invalid = true;
    }
}

void CommandHandler_Init(void)
{
    last_reported_can_loopback_result =
        CAN_LOOPBACK_RESULT_NOT_RUN;

    last_reported_can_protocol_diagnostic_result =
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN;

    CommandHandler_ResetPwmValueEntry();

    CommandHandler_PrintHelp();
    CommandHandler_PrintState();
    CommandHandler_PrintFault();
}

void CommandHandler_Process(void)
{
    uint8_t command = 0U;

    CommandHandler_ReportCanLoopbackResult();
    CommandHandler_ReportCanProtocolDiagnosticResult();

    if (!UartConsole_TryReadByte(
            &command))
    {
        return;
    }

    if (pwm_value_entry_active)
    {
        CommandHandler_ProcessPwmValueByte(
            command
        );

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

        case 'x':
        case 'X':
            CommandHandler_ClearFaultHistory();
            break;

        case 'w':
        case 'W':
            CommandHandler_RequestWatchdogReset();
            break;

        case 'k':
        case 'K':
            CommandHandler_StartCanLoopbackTest();
            break;

        case 'g':
        case 'G':
            CommandHandler_StartCanProtocolDiagnostic();
            break;

        case 'a':
        case 'A':
            CommandHandler_PrintAnalogMeasurement();
            break;

        case '0':
            CommandHandler_SetPwmDuty(0U);
            break;

        case '1':
            CommandHandler_SetPwmDuty(25U);
            break;

        case '2':
            CommandHandler_SetPwmDuty(50U);
            break;

        case '3':
            CommandHandler_SetPwmDuty(75U);
            break;

        case '4':
            CommandHandler_SetPwmDuty(100U);
            break;

        case 'u':
        case 'U':
            CommandHandler_BeginPwmValueEntry();
            break;

        case 'v':
        case 'V':
            CommandHandler_PrintPwmStatus();
            break;

        case '?':
            CommandHandler_PrintHelp();
            break;

        case '\r':
        case '\n':
            break;

        default:
            (void)UartConsole_Write(
                "ERROR: unknown command\r\n"
            );
            break;
    }
}
