/**
 * @file watchdog_manager.c
 * @brief Implements centralized hardware-watchdog ownership and refresh control.
 */

#include "watchdog_manager.h"

#include "iwdg.h"

/*
 * Watchdog refresh is disabled until initialization has completed.
 * This prevents accidental refresh attempts before the IWDG is running.
 */
static bool watchdog_started = false;
static bool refresh_enabled = false;

void WatchdogManager_Init(void)
{
    /*
     * CubeMX-generated initialization configures and starts the IWDG.
     * Once started, the independent watchdog normally cannot be stopped
     * until the MCU resets.
     */
    MX_IWDG_Init();

    watchdog_started = true;
    refresh_enabled = true;
}

void WatchdogManager_Process(void)
{
    if (!watchdog_started)
    {
        return;
    }

    /*
     * During a diagnostic-reset test, normal application processing
     * continues but the watchdog is intentionally no longer refreshed.
     */
    if (!refresh_enabled)
    {
        return;
    }

    /*
     * This is the only location in the application permitted to refresh
     * the hardware watchdog.
     */
    (void)HAL_IWDG_Refresh(&hiwdg);
}

bool WatchdogManager_RequestDiagnosticReset(void)
{
    if (!watchdog_started)
    {
        return false;
    }

    /*
     * Reject repeated requests because the diagnostic reset has already
     * been armed and cannot be cancelled without an MCU reset.
     */
    if (!refresh_enabled)
    {
        return false;
    }

    refresh_enabled = false;
    return true;
}

bool WatchdogManager_IsRefreshEnabled(void)
{
    return watchdog_started && refresh_enabled;
}