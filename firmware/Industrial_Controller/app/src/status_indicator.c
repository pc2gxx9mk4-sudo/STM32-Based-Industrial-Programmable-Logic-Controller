/**
 * @file status_indicator.c
 * @brief Implements non-blocking LED indication for controller states.
 */

#include "status_indicator.h"

#include "controller_hardware_profile.h"
#include "stm32f4xx_hal.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>

#define INITIALIZING_TOGGLE_PERIOD_MS 250U
#define STANDBY_TOGGLE_PERIOD_MS      1000U
#define FAULT_TOGGLE_PERIOD_MS        200U

static uint32_t last_toggle_ms = 0U;
static SystemState previous_state = SYSTEM_STATE_INITIALIZING;
static bool state_initialized = false;
static bool status_indicator_active = false;

/**
 * @brief Returns the LED toggle period for a blinking state.
 *
 * Unknown states intentionally use the FAULT period so an invalid
 * controller state is never visually presented as normal operation.
 *
 * @param state Current controller state.
 * @return Toggle period in milliseconds.
 */
static uint32_t StatusIndicator_GetTogglePeriod(SystemState state)
{
    switch (state)
    {
        case SYSTEM_STATE_INITIALIZING:
            return INITIALIZING_TOGGLE_PERIOD_MS;

        case SYSTEM_STATE_STANDBY:
            return STANDBY_TOGGLE_PERIOD_MS;

        case SYSTEM_STATE_FAULT:
            return FAULT_TOGGLE_PERIOD_MS;

        case SYSTEM_STATE_RUNNING:
            return 0U;

        default:
            return FAULT_TOGGLE_PERIOD_MS;
    }
}

/**
 * @brief Applies the initial LED output when entering a new state.
 *
 * @param state State being entered.
 * @param current_time_ms Current system tick.
 */
static void StatusIndicator_EnterState(
    SystemState state,
    uint32_t current_time_ms)
{
    last_toggle_ms = current_time_ms;

    if (state == SYSTEM_STATE_RUNNING)
    {
        status_indicator_active = true;
        ControllerHardwareProfile_WriteStatusIndicator(true);
    }
    else
    {
        /*
         * Blinking states begin with the LED off so their timing is
         * deterministic after every state transition.
         */
        status_indicator_active = false;
        ControllerHardwareProfile_WriteStatusIndicator(false);
    }
}

void StatusIndicator_Init(void)
{
    /*
     * Start from a known output condition. The first Process() call
     * will apply the pattern for the current system state.
     */
    ControllerHardwareProfile_WriteStatusIndicator(false);
    ControllerHardwareProfile_WriteFaultIndicator(false);

    last_toggle_ms = HAL_GetTick();
    state_initialized = false;
    status_indicator_active = false;
}

void StatusIndicator_Process(void)
{
    const uint32_t current_time_ms = HAL_GetTick();
    const SystemState current_state =
        SystemStateMachine_GetState();

    ControllerHardwareProfile_WriteFaultIndicator(
        current_state == SYSTEM_STATE_FAULT
    );

    if ((!state_initialized) ||
        (current_state != previous_state))
    {
        previous_state = current_state;
        state_initialized = true;

        StatusIndicator_EnterState(
            current_state,
            current_time_ms
        );

        return;
    }

    /*
     * RUNNING uses a continuously illuminated LED and therefore
     * requires no periodic toggling.
     */
    if (current_state == SYSTEM_STATE_RUNNING)
    {
        return;
    }

    const uint32_t toggle_period_ms =
        StatusIndicator_GetTogglePeriod(current_state);

    if ((uint32_t)(current_time_ms - last_toggle_ms)
        >= toggle_period_ms)
    {
        last_toggle_ms = current_time_ms;

        status_indicator_active = !status_indicator_active;
        ControllerHardwareProfile_WriteStatusIndicator(
            status_indicator_active
        );
    }
}
