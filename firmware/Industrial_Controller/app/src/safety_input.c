/**
 * @file safety_input.c
 * @brief Adapts the current PC13 interlock to DigitalInputBank.
 */

#include "safety_input.h"

#include "digital_input_bank.h"
#include "fault_manager.h"
#include "main.h"

#include <stddef.h>
#include <stdint.h>

#define SAFETY_INPUT_CHANNEL       0U
#define SAFETY_INPUT_DEBOUNCE_MS   30U

static bool safety_input_initialized = false;

/**
 * @brief Reads the active-low NUCLEO B1 input as a physical logic level.
 */
static bool SafetyInput_ReadLevel(
    void *context,
    uint8_t channel,
    bool *level_high
)
{
    (void)context;

    if ((channel != SAFETY_INPUT_CHANNEL) ||
        (level_high == NULL))
    {
        return false;
    }

    *level_high =
        HAL_GPIO_ReadPin(
            SAFETY_INPUT_GPIO_Port,
            SAFETY_INPUT_Pin
        ) == GPIO_PIN_SET;
    return true;
}

bool SafetyInput_Init(void)
{
    const DigitalInputBankConfiguration configuration =
    {
        .channel_count = 1U,
        .read = SafetyInput_ReadLevel,
        .read_context = NULL,
        .channels =
        {
            {
                .polarity = DIGITAL_INPUT_ACTIVE_LOW,
                .activation_debounce_ms =
                    SAFETY_INPUT_DEBOUNCE_MS,
                .deactivation_debounce_ms =
                    SAFETY_INPUT_DEBOUNCE_MS
            }
        }
    };

    safety_input_initialized = false;

    if (!DigitalInputBank_Init(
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
