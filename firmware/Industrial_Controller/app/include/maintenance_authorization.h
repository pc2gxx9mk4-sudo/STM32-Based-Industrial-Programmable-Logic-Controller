/**
 * @file maintenance_authorization.h
 * @brief Provides physical, time-bounded firmware-maintenance authority.
 */

#ifndef MAINTENANCE_AUTHORIZATION_H
#define MAINTENANCE_AUTHORIZATION_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Default continuous raw-input debounce interval. */
#define MAINTENANCE_AUTHORIZATION_DEFAULT_DEBOUNCE_MS       50U

/** @brief Default continuous healthy qualification interval. */
#define MAINTENANCE_AUTHORIZATION_DEFAULT_QUALIFICATION_MS  2000U

/** @brief Default maximum authorization window. */
#define MAINTENANCE_AUTHORIZATION_DEFAULT_WINDOW_MS         300000U

/** @brief Lifecycle state of the physical maintenance authorization. */
typedef enum
{
    MAINTENANCE_AUTHORIZATION_STATE_DISABLED = 0,
    MAINTENANCE_AUTHORIZATION_STATE_LOCKED,
    MAINTENANCE_AUTHORIZATION_STATE_DEBOUNCING,
    MAINTENANCE_AUTHORIZATION_STATE_QUALIFYING,
    MAINTENANCE_AUTHORIZATION_STATE_AUTHORIZED,
    MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE
} MaintenanceAuthorizationState;

/** @brief Stable result of the latest policy transition. */
typedef enum
{
    MAINTENANCE_AUTHORIZATION_RESULT_NONE = 0,
    MAINTENANCE_AUTHORIZATION_RESULT_INPUT_UNAVAILABLE,
    MAINTENANCE_AUTHORIZATION_RESULT_LOCKED,
    MAINTENANCE_AUTHORIZATION_RESULT_DEBOUNCING,
    MAINTENANCE_AUTHORIZATION_RESULT_WAITING_SAFE,
    MAINTENANCE_AUTHORIZATION_RESULT_AUTHORIZED,
    MAINTENANCE_AUTHORIZATION_RESULT_REVOKED,
    MAINTENANCE_AUTHORIZATION_RESULT_TIMEOUT,
    MAINTENANCE_AUTHORIZATION_RESULT_SESSION_COMPLETE,
    MAINTENANCE_AUTHORIZATION_RESULT_SAFE_STOP_FAILED,
    MAINTENANCE_AUTHORIZATION_RESULT_INVALID_CONFIGURATION,
    MAINTENANCE_AUTHORIZATION_RESULT_INVALID_SAMPLE
} MaintenanceAuthorizationResult;

/** @brief Target callback for an immediate safe-STANDBY operation. */
typedef bool (*MaintenanceAuthorizationSafeStandbyCallback)(
    void *context
);

/** @brief Immutable physical-input and timing policy. */
typedef struct
{
    bool input_available;
    uint32_t debounce_ms;
    uint32_t qualification_ms;
    uint32_t authorization_window_ms;
    MaintenanceAuthorizationSafeStandbyCallback force_safe_standby;
    void *context;
} MaintenanceAuthorizationConfiguration;

/** @brief Cached observations supplied once per main-loop iteration. */
typedef struct
{
    bool raw_service_request;
    bool standby;
    bool no_active_fault;
    bool pwm_safe;
    bool digital_outputs_safe;
    bool control_lease_inactive;
    bool update_stack_ready;
    bool update_session_active;
    bool watchdog_refresh_enabled;
} MaintenanceAuthorizationSample;

/** @brief Cached, peripheral-free diagnostic state. */
typedef struct
{
    bool initialized;
    bool input_available;
    bool raw_service_request;
    bool debounced_service_request;
    bool run_inhibited;
    bool authorized;
    bool qualification_tracking;
    bool update_session_seen;
    MaintenanceAuthorizationState state;
    MaintenanceAuthorizationResult last_result;
    uint32_t debounce_ms;
    uint32_t qualification_ms;
    uint32_t authorization_window_ms;
    uint32_t debounce_elapsed_ms;
    uint32_t qualification_elapsed_ms;
    uint32_t authorization_elapsed_ms;
    uint32_t initialization_attempts;
    uint32_t process_count;
    uint32_t assertion_count;
    uint32_t safe_stop_request_count;
    uint32_t safe_stop_failure_count;
    uint32_t qualification_reset_count;
    uint32_t authorization_count;
    uint32_t revocation_count;
    uint32_t timeout_count;
    uint32_t session_completion_count;
    uint32_t invalid_sample_count;
} MaintenanceAuthorizationSnapshot;

/**
 * @brief Initializes physical maintenance policy without reading a GPIO.
 *
 * @param configuration Fixed target binding and timing configuration.
 * @return true when configuration was accepted, including an intentionally
 *         unavailable input; otherwise false.
 */
bool MaintenanceAuthorization_Init(
    const MaintenanceAuthorizationConfiguration *configuration
);

/**
 * @brief Processes one cached observation without blocking.
 *
 * @param now_ms Current monotonic millisecond tick.
 * @param sample Current physical and safety observations.
 */
void MaintenanceAuthorization_Process(
    uint32_t now_ms,
    const MaintenanceAuthorizationSample *sample
);

/** @brief Returns true only during a qualified authorization window. */
bool MaintenanceAuthorization_IsAuthorized(void);

/** @brief Returns true while maintenance intent forbids entry to RUNNING. */
bool MaintenanceAuthorization_IsRunInhibited(void);

/** @brief Revokes any in-progress or active maintenance authorization. */
void MaintenanceAuthorization_Revoke(void);

/** @brief Copies the cached diagnostic state without reading peripherals. */
bool MaintenanceAuthorization_GetSnapshot(
    MaintenanceAuthorizationSnapshot *snapshot
);

/** @brief Converts a lifecycle state to a stable English string. */
const char *MaintenanceAuthorization_StateToString(
    MaintenanceAuthorizationState state
);

/** @brief Converts a result to a stable English string. */
const char *MaintenanceAuthorization_ResultToString(
    MaintenanceAuthorizationResult result
);

#endif /* MAINTENANCE_AUTHORIZATION_H */
