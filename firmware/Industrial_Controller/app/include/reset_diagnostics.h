/**
 * @file reset_diagnostics.h
 * @brief Captures and reports the controller's hardware reset cause.
 */

#ifndef RESET_DIAGNOSTICS_H
#define RESET_DIAGNOSTICS_H

/**
 * @brief Reset causes recognized by the controller.
 */
typedef enum
{
    RESET_CAUSE_UNKNOWN = 0,
    RESET_CAUSE_POWER_ON_OR_BROWNOUT,
    RESET_CAUSE_PIN,
    RESET_CAUSE_SOFTWARE,
    RESET_CAUSE_INDEPENDENT_WATCHDOG,
    RESET_CAUSE_MULTIPLE
} ResetCause;

/**
 * @brief Captures the hardware reset flags and then clears them.
 *
 * This function must be called once during startup before any other
 * module clears the RCC reset flags.
 */
void ResetDiagnostics_CaptureAndClear(void);

/**
 * @brief Returns the reset cause captured during startup.
 *
 * @return Previously captured reset cause.
 */
ResetCause ResetDiagnostics_GetCause(void);

/**
 * @brief Converts a reset cause into a diagnostic string.
 *
 * @param cause Reset cause to convert.
 * @return Constant string describing the reset cause.
 */
const char *ResetDiagnostics_CauseToString(ResetCause cause);

#endif /* RESET_DIAGNOSTICS_H */
