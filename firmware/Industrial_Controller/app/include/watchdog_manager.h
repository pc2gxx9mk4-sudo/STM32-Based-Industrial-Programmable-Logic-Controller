/**
 * @file watchdog_manager.h
 * @brief Provides centralized ownership of the hardware watchdog.
 */

#ifndef WATCHDOG_MANAGER_H
#define WATCHDOG_MANAGER_H

#include <stdbool.h>

/**
 * @brief Initializes and starts the independent hardware watchdog.
 *
 * After this function completes, the watchdog cannot normally be
 * disabled until the MCU resets.
 */
void WatchdogManager_Init(void);

/**
 * @brief Refreshes the watchdog when normal application execution continues.
 *
 * This function should be called from one centralized location in the
 * main application loop. Other modules must not refresh the watchdog directly.
 */
void WatchdogManager_Process(void);

/**
 * @brief Intentionally stops watchdog refresh for diagnostic testing.
 *
 * After this request is accepted, watchdog refresh remains disabled until
 * the hardware watchdog resets the MCU.
 *
 * @return true if the diagnostic reset was armed; otherwise false.
 */
bool WatchdogManager_RequestDiagnosticReset(void);

/**
 * @brief Reports whether watchdog refresh is currently permitted.
 *
 * @return true if normal refresh is enabled; otherwise false.
 */
bool WatchdogManager_IsRefreshEnabled(void);

#endif /* WATCHDOG_MANAGER_H */