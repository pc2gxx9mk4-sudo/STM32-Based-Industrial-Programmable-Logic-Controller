/**
 * @file safety_input.c
 * @brief Adapts the selected board interlock to DigitalInputBank.
 */

#include "safety_input.h"

#include "controller_hardware_profile.h"
#include "digital_input_bank.h"
#include "fault_manager.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

#define SAFETY_INPUT_CHANNEL       0U

static bool safety_input_initialized = false;

bool SafetyInput_Init(void)
{
    DigitalInputBankConfiguration configuration;

    safety_input_initialized = false;

    if (!ControllerHardwareProfile_GetDigitalInputConfiguration(
            &configuration) ||
        !DigitalInputBank_Init(
            &configuration,
            HAL_GetTick()))
    {
        return false;
    }

    safety_input_initialized = true;
    return true;
}

void SafetyInput_Process(void)
{
    if (!safety_input_initialized)
    {
        return;
    }

    (void)DigitalInputBank_Process(HAL_GetTick());

    if (SafetyInput_IsActive() &&
        !FaultManager_IsActive())
    {
        (void)FaultManager_Activate(
            FAULT_SAFETY_INPUT
        );
    }
}

bool SafetyInput_IsActive(void)
{
    DigitalInputChannelSnapshot snapshot;

    if (!safety_input_initialized ||
        !DigitalInputBank_GetChannelSnapshot(
            SAFETY_INPUT_CHANNEL,
            &snapshot))
    {
        return true;
    }

    return
        !snapshot.sample_valid ||
        snapshot.debounced_active;
}
