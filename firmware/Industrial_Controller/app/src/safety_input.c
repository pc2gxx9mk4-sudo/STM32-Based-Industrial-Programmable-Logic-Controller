/**
 * @file safety_input.c
 * @brief Implements debounced monitoring of the active-low safety input.
 */

#include "safety_input.h"

#include "fault_manager.h"
#include "main.h"

#include <stdint.h>

#define SAFETY_INPUT_DEBOUNCE_MS 30U

/*
 * candidate_active tracks the latest raw GPIO interpretation.
 * The candidate must remain unchanged for the complete debounce
 * interval before it becomes the confirmed debounced state.
 */
static bool candidate_active = false;
static bool debounced_active = false;
static uint32_t candidate_since_ms = 0U;
static bool initialized = false;

/**
 * @brief Reads and interprets the physical safety-input level.
 *
 * The NUCLEO-F446RE user button on PC13 is active-low:
 * released = GPIO_PIN_SET, pressed = GPIO_PIN_RESET.
 */
static bool SafetyInput_ReadRawActive(void)
{
    return HAL_GPIO_ReadPin(
               SAFETY_INPUT_GPIO_Port,
               SAFETY_INPUT_Pin
           ) == GPIO_PIN_RESET;
}

void SafetyInput_Init(void)
{
    candidate_active = SafetyInput_ReadRawActive();

    /*
     * Even if the button is pressed during startup, require the full
     * debounce interval before confirming the safety condition.
     */
    debounced_active = false;
    candidate_since_ms = HAL_GetTick();
    initialized = true;
}

void SafetyInput_Process(void)
{
    if (!initialized)
    {
        return;
    }

    const uint32_t now_ms = HAL_GetTick();
    const bool raw_active = SafetyInput_ReadRawActive();

    /*
     * Any raw-level change restarts the debounce interval.
     */
    if (raw_active != candidate_active)
    {
        candidate_active = raw_active;
        candidate_since_ms = now_ms;
        return;
    }

    /*
     * Unsigned subtraction remains correct when HAL_GetTick()
     * eventually wraps around.
     */
    if ((now_ms - candidate_since_ms) <
        SAFETY_INPUT_DEBOUNCE_MS)
    {
        return;
    }

    debounced_active = candidate_active;

    /*
     * Reassert the safety fault whenever the input remains active and
     * no other fault is currently recorded. Releasing the button does
     * not clear the fault because safety faults are latched.
     */
    if (debounced_active &&
        !FaultManager_IsActive())
    {
        (void)FaultManager_Activate(
            FAULT_SAFETY_INPUT
        );
    }
}

bool SafetyInput_IsActive(void)
{
    return debounced_active;
}