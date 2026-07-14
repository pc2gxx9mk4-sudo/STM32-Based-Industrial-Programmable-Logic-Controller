/**
 * @file reset_diagnostics.c
 * @brief Implements startup reset-cause capture and reporting.
 */

#include "reset_diagnostics.h"

#include "stm32f4xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The hardware flags are cleared after startup, so the interpreted
 * result must be retained privately by this module.
 */
static ResetCause captured_cause = RESET_CAUSE_UNKNOWN;

void ResetDiagnostics_CaptureAndClear(void)
{
    const bool watchdog_reset =
        __HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST) != 0U;

    const bool software_reset =
        __HAL_RCC_GET_FLAG(RCC_FLAG_SFTRST) != 0U;

    const bool power_reset =
        (__HAL_RCC_GET_FLAG(RCC_FLAG_PORRST) != 0U) ||
        (__HAL_RCC_GET_FLAG(RCC_FLAG_BORRST) != 0U);

    /*
     * A power-on sequence may also leave the pin-reset flag set.
     * In that case, treat it as one power-reset category rather than
     * incorrectly reporting two independent reset causes.
     */
    const bool pin_reset =
        (__HAL_RCC_GET_FLAG(RCC_FLAG_PINRST) != 0U) &&
        !power_reset;

    /*
 * STM32 reset flags may overlap. For example, an independent-watchdog
 * reset may also leave the pin-reset flag set. Interpret the flags
 * using a defined priority instead of counting every asserted flag
 * as an independent reset event.
 */
if (watchdog_reset)
{
    captured_cause = RESET_CAUSE_INDEPENDENT_WATCHDOG;
}
else if (software_reset)
{
    captured_cause = RESET_CAUSE_SOFTWARE;
}
else if (power_reset)
{
    captured_cause = RESET_CAUSE_POWER_ON_OR_BROWNOUT;
}
else if (pin_reset)
{
    captured_cause = RESET_CAUSE_PIN;
}
else
{
    captured_cause = RESET_CAUSE_UNKNOWN;
}

    /*
     * Clear the RCC flags only after the diagnostic result has been
     * preserved in this module.
     */
    __HAL_RCC_CLEAR_RESET_FLAGS();
}

ResetCause ResetDiagnostics_GetCause(void)
{
    return captured_cause;
}

const char *ResetDiagnostics_CauseToString(ResetCause cause)
{
    switch (cause)
    {
        case RESET_CAUSE_POWER_ON_OR_BROWNOUT:
            return "POWER_ON_OR_BROWNOUT";

        case RESET_CAUSE_PIN:
            return "PIN_RESET";

        case RESET_CAUSE_SOFTWARE:
            return "SOFTWARE_RESET";

        case RESET_CAUSE_INDEPENDENT_WATCHDOG:
            return "INDEPENDENT_WATCHDOG";

        case RESET_CAUSE_MULTIPLE:
            return "MULTIPLE";

        case RESET_CAUSE_UNKNOWN:
        default:
            return "UNKNOWN";
    }
}