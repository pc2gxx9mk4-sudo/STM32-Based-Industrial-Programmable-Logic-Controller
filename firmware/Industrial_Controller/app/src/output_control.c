/**
 * @file output_control.c
 * @brief Implements fail-safe prototype digital-output control.
 */

#include "output_control.h"

#include "fault_manager.h"
#include "main.h"
#include "system_state_machine.h"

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

/**
 * @brief Last output state commanded by this module.
 */
static bool output_enabled = false;

/**
 * @brief Writes one fail-safe state to the physical GPIO.
 *
 * @param enabled true to drive the active-high output high;
 *                false to drive it low.
 */
static void OutputControl_Write(bool enabled)
{
    HAL_GPIO_WritePin(
        OUTPUT_ENABLE_GPIO_Port,
        OUTPUT_ENABLE_Pin,
        enabled ? GPIO_PIN_SET : GPIO_PIN_RESET
    );

    output_enabled = enabled;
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

void OutputControl_Init(void)
{
    /*
     * Always begin in the safe disabled state, regardless of the current
     * state-machine value.
     */
    OutputControl_Write(false);
}

void OutputControl_Process(void)
{
    const bool should_enable =
        OutputControl_ShouldEnable();

    /*
     * Avoid unnecessary GPIO writes while still reevaluating all safety
     * conditions on every main-loop iteration.
     */
    if (should_enable != output_enabled)
    {
        OutputControl_Write(should_enable);
    }
}

bool OutputControl_IsEnabled(void)
{
    return output_enabled;
}
