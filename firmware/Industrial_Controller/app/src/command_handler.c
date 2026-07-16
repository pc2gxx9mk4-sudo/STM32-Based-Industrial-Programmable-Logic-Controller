/**
 * @file command_handler.c
 * @brief Implements diagnostic console command processing.
 */

#include "command_handler.h"

#include "analog_monitor.h"
#include "can_service.h"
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
#include <string.h>

/**
 * @brief Standard CAN identifier used by the internal loopback test.
 */
#define CAN_LOOPBACK_TEST_ID          0x321U

/**
 * @brief Maximum time allowed for receiving the looped-back CAN frame.
 */
#define CAN_LOOPBACK_TEST_TIMEOUT_MS  100U

/**
 * @brief Indicates whether a CAN loopback frame is awaiting reception.
 */
static bool can_loopback_test_pending = false;

/**
 * @brief System tick captured when the CAN test frame was submitted.
 */
static uint32_t can_loopback_test_start_ms = 0U;

/**
 * @brief Known payload used to verify CAN data integrity.
 */
static const uint8_t can_loopback_test_payload[] =
{
    0x43U, /* ASCII 'C' */
    0x41U, /* ASCII 'A' */
    0x4EU, /* ASCII 'N' */
    0x01U
};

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
        "k=CAN loopback test, "
        "a=analog measurement\r\n"
        "0/1/2/3/4=PWM 0/25/50/75/100%, "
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
        /*
         * The controller continues running temporarily, but the watchdog
         * is no longer refreshed and will eventually reset the MCU.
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
 * @brief Starts one non-blocking CAN internal-loopback test.
 */
static void CommandHandler_StartCanLoopbackTest(void)
{
    CanFrame frame = {0};

    if (can_loopback_test_pending)
    {
        (void)UartConsole_Write(
            "CAN_TEST: BUSY\r\n"
        );

        return;
    }

    if (!CanService_IsReady())
    {
        (void)UartConsole_Write(
            "CAN_TEST: SERVICE NOT READY\r\n"
        );

        return;
    }

    frame.id = CAN_LOOPBACK_TEST_ID;
    frame.id_type = CAN_ID_STANDARD;

    frame.data_length =
        (uint8_t)sizeof(
            can_loopback_test_payload
        );

    memcpy(
        frame.data,
        can_loopback_test_payload,
        sizeof(can_loopback_test_payload)
    );

    if (!CanService_Send(&frame))
    {
        (void)UartConsole_Write(
            "CAN_TEST: SEND FAILED\r\n"
        );

        return;
    }

    can_loopback_test_start_ms =
        HAL_GetTick();

    can_loopback_test_pending = true;

    (void)UartConsole_Write(
        "CAN_TEST: SENT\r\n"
    );
}

/**
 * @brief Processes a pending CAN loopback test without blocking.
 */
static void CommandHandler_ProcessCanLoopbackTest(void)
{
    CanFrame received_frame = {0};

    if (!can_loopback_test_pending)
    {
        return;
    }

    if (CanService_TryReceive(
            &received_frame))
    {
        const bool id_matches =
            (received_frame.id_type ==
             CAN_ID_STANDARD) &&
            (received_frame.id ==
             CAN_LOOPBACK_TEST_ID);

        const bool length_matches =
            received_frame.data_length ==
            (uint8_t)sizeof(
                can_loopback_test_payload
            );

        const bool payload_matches =
            length_matches &&
            (memcmp(
                received_frame.data,
                can_loopback_test_payload,
                sizeof(
                    can_loopback_test_payload
                )
            ) == 0);

        can_loopback_test_pending = false;

        if (id_matches &&
            length_matches &&
            payload_matches)
        {
            (void)UartConsole_Write(
                "CAN_TEST: PASS\r\n"
            );
        }
        else
        {
            (void)UartConsole_Write(
                "CAN_TEST: FAIL FRAME MISMATCH\r\n"
            );
        }

        return;
    }

    /*
     * Unsigned subtraction keeps the timeout check valid when
     * HAL_GetTick() wraps around.
     */
    if ((uint32_t)(
            HAL_GetTick() -
            can_loopback_test_start_ms
        ) >= CAN_LOOPBACK_TEST_TIMEOUT_MS)
    {
        can_loopback_test_pending = false;

        (void)UartConsole_Write(
            "CAN_TEST: FAIL TIMEOUT\r\n"
        );
    }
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

    /*
     * PA8 uses MODER bits 17:16.
     * Value 2 means alternate-function mode.
     */
    const uint32_t pa8_mode =
        (GPIOA->MODER >> 16U) &
        0x3U;

    /*
     * PA8 uses the first four bits of AFR[1].
     * Value 1 means AF1, which connects PA8 to TIM1_CH1.
     */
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
 * @brief Sets one diagnostic PWM duty-cycle preset.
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
     * Continue servicing CAN reception and timeout handling even when
     * no new UART command is available.
     */
    CommandHandler_ProcessCanLoopbackTest();

    /*
     * UART reception is non-blocking so this module cannot delay the
     * safety input, outputs, watchdog, or monitoring modules.
     */
    if (!UartConsole_TryReadByte(
            &command))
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

        case 'v':
        case 'V':
            CommandHandler_PrintPwmStatus();
            break;

        case '?':
            CommandHandler_PrintHelp();
            break;

        case '\r':
        case '\n':
            /* Terminal line-ending characters require no action. */
            break;

        default:
            (void)UartConsole_Write(
                "ERROR: unknown command\r\n"
            );
            break;
    }
}