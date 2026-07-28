/**
 * @file application_trial_monitor.h
 * @brief Confirms a trial image only after continuous safe application health.
 */

#ifndef APPLICATION_TRIAL_MONITOR_H
#define APPLICATION_TRIAL_MONITOR_H

#include "boot_metadata.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Required continuous healthy STANDBY interval. */
#define APPLICATION_TRIAL_HEALTH_INTERVAL_MS 10000UL

/** @brief Stores one exact confirmed successor. */
typedef bool (*ApplicationTrialStoreCallback)(
    const BootMetadata *metadata,
    void *context
);

/** @brief Immutable application identity and store binding. */
typedef struct
{
    uint32_t product_id;
    uint32_t release_counter;
    ApplicationTrialStoreCallback store;
    void *context;
} ApplicationTrialMonitorConfiguration;

/** @brief Read-only safety and readiness observation for one main-loop pass. */
typedef struct
{
    bool standby;
    bool no_active_fault;
    bool pwm_safe;
    bool digital_outputs_safe;
    bool required_modules_ready;
    bool safety_input_inactive;
    bool watchdog_refresh_enabled;
} ApplicationTrialHealthSample;

/** @brief Trial confirmation state. */
typedef enum
{
    APPLICATION_TRIAL_STATE_DISABLED = 0,
    APPLICATION_TRIAL_STATE_WAITING_HEALTH,
    APPLICATION_TRIAL_STATE_QUALIFYING,
    APPLICATION_TRIAL_STATE_CONFIRMED,
    APPLICATION_TRIAL_STATE_FAILED
} ApplicationTrialMonitorState;

/** @brief Stable trial confirmation result. */
typedef enum
{
    APPLICATION_TRIAL_RESULT_NONE = 0,
    APPLICATION_TRIAL_RESULT_NOT_TRIAL,
    APPLICATION_TRIAL_RESULT_WAITING,
    APPLICATION_TRIAL_RESULT_CONFIRMATION_STORED,
    APPLICATION_TRIAL_RESULT_INVALID_CONFIGURATION,
    APPLICATION_TRIAL_RESULT_INVALID_METADATA,
    APPLICATION_TRIAL_RESULT_IMAGE_MISMATCH,
    APPLICATION_TRIAL_RESULT_POLICY_FAILURE,
    APPLICATION_TRIAL_RESULT_STORE_FAILURE
} ApplicationTrialMonitorResult;

/** @brief Cached diagnostics for application health qualification. */
typedef struct
{
    bool initialized;
    bool enabled;
    bool health_tracking;
    ApplicationTrialMonitorState state;
    ApplicationTrialMonitorResult last_result;
    uint32_t health_start_ms;
    uint32_t last_healthy_duration_ms;
    uint32_t process_calls;
    uint32_t healthy_samples;
    uint32_t unhealthy_samples;
    uint32_t health_resets;
    uint32_t confirmation_attempts;
    uint32_t successful_confirmations;
    uint32_t store_failures;
} ApplicationTrialMonitorSnapshot;

/** @brief Initializes against one already-loaded boot metadata record. */
bool ApplicationTrialMonitor_Init(
    const ApplicationTrialMonitorConfiguration *configuration,
    const BootMetadata *metadata
);

/** @brief Advances health timing and stores at most one confirmation. */
void ApplicationTrialMonitor_Process(
    uint32_t now_ms,
    const ApplicationTrialHealthSample *sample
);

/** @brief Copies cached diagnostics. */
bool ApplicationTrialMonitor_GetSnapshot(
    ApplicationTrialMonitorSnapshot *snapshot
);

/** @brief Converts state to a stable English string. */
const char *ApplicationTrialMonitor_StateToString(
    ApplicationTrialMonitorState state
);

/** @brief Converts result to a stable English string. */
const char *ApplicationTrialMonitor_ResultToString(
    ApplicationTrialMonitorResult result
);

#endif /* APPLICATION_TRIAL_MONITOR_H */
