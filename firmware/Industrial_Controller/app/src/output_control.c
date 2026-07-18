/**
 * @file output_control.c
 * @brief Implements the current PB5 adapter and system output policy.
 */

#include "output_control.h"

#include "digital_output_bank.h"
#include "fault_manager.h"
#include "main.h"
#include "system_state_machine.h"

#include <stddef.h>
#include <stdint.h>

/*
 * Change this one line only if the running-state enum in
 * system_state_machine.h is named SYSTEM_STATE_RUN instead.
 */
#define OUTPUT_CONTROL_ACTIVE_STATE SYSTEM_STATE_RUNNING

#ifndef OUTPUT_ENABLE_Pin
#error "OUTPUT_ENABLE_Pin is not defined. Configure OUTPUT_ENABLE in STM32CubeMX."
#endif

#ifndef OUTPUT_ENABLE_GPIO_Port
#error "OUTPUT_ENABLE_GPIO_Port is not defined. Configure OUTPUT_ENABLE in STM32CubeMX."
#endif

static bool output_control_initialized = false;

/**
 * @brief Writes one fail-safe state to the physical GPIO.
 *
 * @param context Unused board callback context.
 * @param channel Zero-based channel; only channel zero is supported.
 * @param enabled true to drive the active-high output high; false to drive it
 *                low.
 * @return true for channel zero; otherwise false.
 */
static bool OutputControl_WriteChannel(
    void *context,
    uint8_t channel,
    bool enabled
)
{
    (void)context;

    if (channel != 0U)
    {
        return false;
    }

    HAL_GPIO_WritePin(
        OUTPUT_ENABLE_GPIO_Port,
        OUTPUT_ENABLE_Pin,
        enabled ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
    return true;
}

/**
 * @brief Determines whether all conditions permit output activation.
 *
 * @return true only when the system is running and no fault is active.
 */
static bool OutputControl_ShouldEnable(void)
{
    const bool system_is_running =
        SystemStateMachine_GetState() ==
        OUTPUT_CONTROL_ACTIVE_STATE;

    const bool fault_is_active =
        FaultManager_IsActive();

    return system_is_running && !fault_is_active;
}

bool OutputControl_Init(void)
{
    const DigitalOutputBankConfiguration configuration =
    {
        .channel_count = 1U,
        .write_channel = OutputControl_WriteChannel,
        .set_driver_enabled = NULL,
        .read_driver_fault = NULL,
        .context = NULL
    };

    output_control_initialized = false;

    if (!DigitalOutputBank_Init(&configuration))
    {
        return false;
    }

    output_control_initialized = true;
    return true;
}

void OutputControl_Process(void)
{
    const bool outputs_permitted =
        OutputControl_ShouldEnable();

    if (!output_control_initialized)
    {
        return;
    }

    if (outputs_permitted &&
        !DigitalOutputBank_SetRequested(0U, true))
    {
        if (!FaultManager_IsActive())
        {
            (void)FaultManager_Activate(
                FAULT_OUTPUT_CONTROL
            );
        }
        return;
    }

    if (!DigitalOutputBank_Process(
            outputs_permitted) &&
        !FaultManager_IsActive())
    {
        (void)FaultManager_Activate(
            FAULT_OUTPUT_CONTROL
        );
    }
}

bool OutputControl_ForceSafeOff(
    OutputControlSafeOffReason reason
)
{
    DigitalOutputSafeOffReason bank_reason;

    switch (reason)
    {
        case OUTPUT_CONTROL_SAFE_OFF_STOP_REQUEST:
            bank_reason =
                DIGITAL_OUTPUT_SAFE_OFF_STOP_REQUEST;
            break;

        case OUTPUT_CONTROL_SAFE_OFF_CRITICAL_FAULT:
            bank_reason =
                DIGITAL_OUTPUT_SAFE_OFF_CRITICAL_FAULT;
            break;

        case OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE:
            bank_reason =
                DIGITAL_OUTPUT_SAFE_OFF_MAINTENANCE;
            break;

        case OUTPUT_CONTROL_SAFE_OFF_EXPLICIT:
        default:
            bank_reason =
                DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT;
            break;
    }

    return DigitalOutputBank_ForceSafeOff(bank_reason);
}

bool OutputControl_IsReady(void)
{
    return
        output_control_initialized &&
        DigitalOutputBank_IsReady();
}

bool OutputControl_IsEnabled(void)
{
    DigitalOutputBankSnapshot snapshot;

    if (!output_control_initialized ||
        !DigitalOutputBank_GetSnapshot(&snapshot) ||
        (snapshot.channel_count == 0U))
    {
        return false;
    }

    return snapshot.applied[0];
}

bool OutputControl_CanClearFault(void)
{
    DigitalOutputBankSnapshot snapshot;

    if (!OutputControl_IsReady() ||
        !DigitalOutputBank_GetSnapshot(&snapshot))
    {
        return false;
    }

    if (!snapshot.fault_monitor_supported)
    {
        return true;
    }

    return
        snapshot.fault_sample_valid &&
        !snapshot.driver_fault_active;
}
