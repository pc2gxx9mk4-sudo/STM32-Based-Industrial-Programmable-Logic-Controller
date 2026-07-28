/**
 * @file output_control.c
 * @brief Implements profile-selected output adaptation and system policy.
 */

#include "output_control.h"

#include "controller_hardware_profile.h"
#include "digital_output_bank.h"
#include "fault_manager.h"
#include "system_state_machine.h"

#include <stdint.h>

/*
 * Change this one line only if the running-state enum in
 * system_state_machine.h is named SYSTEM_STATE_RUN instead.
 */
#define OUTPUT_CONTROL_ACTIVE_STATE SYSTEM_STATE_RUNNING

static bool output_control_initialized = false;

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
    DigitalOutputBankConfiguration configuration;

    output_control_initialized = false;

    if (!ControllerHardwareProfile_GetDigitalOutputConfiguration(
            &configuration) ||
        !DigitalOutputBank_Init(&configuration))
    {
        return false;
    }

    output_control_initialized = true;
    return true;
}

bool OutputControl_SetChannelRequested(
    uint8_t channel,
    bool active
)
{
    return
        output_control_initialized &&
        DigitalOutputBank_SetRequested(channel, active);
}

uint8_t OutputControl_GetChannelCount(void)
{
    DigitalOutputBankSnapshot snapshot;

    if (!output_control_initialized ||
        !DigitalOutputBank_GetSnapshot(&snapshot))
    {
        return 0U;
    }

    return snapshot.channel_count;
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
        ControllerHardwareProfile_UsesAutomaticOutputRequest() &&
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

bool OutputControl_GetSnapshot(
    DigitalOutputBankSnapshot *snapshot
)
{
    return
        output_control_initialized &&
        DigitalOutputBank_GetSnapshot(snapshot);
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
