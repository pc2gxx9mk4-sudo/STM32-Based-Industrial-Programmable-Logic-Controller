/**
 * @file maintenance_authorization.c
 * @brief Implements fail-closed physical maintenance qualification.
 */

#include "maintenance_authorization.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifndef MAINTENANCE_AUTHORIZATION_TEST_COUNTER_MAX
#define MAINTENANCE_AUTHORIZATION_TEST_COUNTER_MAX  UINT32_MAX
#endif

_Static_assert(
    MAINTENANCE_AUTHORIZATION_TEST_COUNTER_MAX <= UINT32_MAX,
    "Maintenance counter maximum must fit uint32_t"
);

typedef struct
{
    MaintenanceAuthorizationConfiguration configuration;
    MaintenanceAuthorizationSnapshot snapshot;
    uint32_t debounce_started_ms;
    uint32_t qualification_started_ms;
    uint32_t authorization_started_ms;
} MaintenanceAuthorizationContext;

static MaintenanceAuthorizationContext maintenance_context;

static void MaintenanceAuthorization_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < MAINTENANCE_AUTHORIZATION_TEST_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static bool MaintenanceAuthorization_IsSafe(
    const MaintenanceAuthorizationSample *sample
)
{
    return
        sample->standby &&
        sample->no_active_fault &&
        sample->pwm_safe &&
        sample->digital_outputs_safe &&
        sample->control_lease_inactive &&
        sample->update_stack_ready &&
        sample->watchdog_refresh_enabled;
}

static void MaintenanceAuthorization_EnterLocked(void)
{
    maintenance_context.snapshot.state =
        MAINTENANCE_AUTHORIZATION_STATE_LOCKED;
    maintenance_context.snapshot.last_result =
        MAINTENANCE_AUTHORIZATION_RESULT_LOCKED;
    maintenance_context.snapshot.raw_service_request = false;
    maintenance_context.snapshot.debounced_service_request = false;
    maintenance_context.snapshot.run_inhibited = false;
    maintenance_context.snapshot.authorized = false;
    maintenance_context.snapshot.qualification_tracking = false;
    maintenance_context.snapshot.update_session_seen = false;
    maintenance_context.snapshot.debounce_elapsed_ms = 0U;
    maintenance_context.snapshot.qualification_elapsed_ms = 0U;
    maintenance_context.snapshot.authorization_elapsed_ms = 0U;
}

static void MaintenanceAuthorization_EnterWaitRelease(
    MaintenanceAuthorizationResult result,
    bool count_revocation
)
{
    const bool was_authorized =
        maintenance_context.snapshot.authorized;

    maintenance_context.snapshot.state =
        MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE;
    maintenance_context.snapshot.last_result = result;
    maintenance_context.snapshot.debounced_service_request = false;
    maintenance_context.snapshot.run_inhibited = true;
    maintenance_context.snapshot.authorized = false;
    maintenance_context.snapshot.qualification_tracking = false;
    maintenance_context.snapshot.update_session_seen = false;
    maintenance_context.snapshot.qualification_elapsed_ms = 0U;

    if (count_revocation || was_authorized)
    {
        MaintenanceAuthorization_Increment(
            &maintenance_context.snapshot.revocation_count
        );
    }
}

static bool MaintenanceAuthorization_RequestSafeStopIfNeeded(
    const MaintenanceAuthorizationSample *sample
)
{
    if (sample->standby &&
        sample->pwm_safe &&
        sample->digital_outputs_safe)
    {
        return true;
    }

    MaintenanceAuthorization_Increment(
        &maintenance_context.snapshot.safe_stop_request_count
    );

    if (!maintenance_context.configuration.force_safe_standby(
            maintenance_context.configuration.context))
    {
        MaintenanceAuthorization_Increment(
            &maintenance_context.snapshot.safe_stop_failure_count
        );
        return false;
    }

    return true;
}

static void MaintenanceAuthorization_ProcessLocked(
    uint32_t now_ms,
    const MaintenanceAuthorizationSample *sample
)
{
    if (!sample->raw_service_request)
    {
        MaintenanceAuthorization_EnterLocked();
        return;
    }

    maintenance_context.snapshot.raw_service_request = true;
    maintenance_context.snapshot.run_inhibited = true;
    MaintenanceAuthorization_Increment(
        &maintenance_context.snapshot.assertion_count
    );

    if (!MaintenanceAuthorization_RequestSafeStopIfNeeded(sample))
    {
        MaintenanceAuthorization_EnterWaitRelease(
            MAINTENANCE_AUTHORIZATION_RESULT_SAFE_STOP_FAILED,
            false
        );
        return;
    }

    maintenance_context.debounce_started_ms = now_ms;
    maintenance_context.snapshot.debounce_elapsed_ms = 0U;
    maintenance_context.snapshot.state =
        MAINTENANCE_AUTHORIZATION_STATE_DEBOUNCING;
    maintenance_context.snapshot.last_result =
        MAINTENANCE_AUTHORIZATION_RESULT_DEBOUNCING;
}

static void MaintenanceAuthorization_ProcessQualifying(
    uint32_t now_ms,
    const MaintenanceAuthorizationSample *sample
)
{
    maintenance_context.snapshot.debounced_service_request = true;

    if (!MaintenanceAuthorization_IsSafe(sample))
    {
        if (maintenance_context.snapshot.qualification_tracking)
        {
            MaintenanceAuthorization_Increment(
                &maintenance_context.snapshot.qualification_reset_count
            );
        }

        maintenance_context.snapshot.qualification_tracking = false;
        maintenance_context.snapshot.qualification_elapsed_ms = 0U;
        maintenance_context.snapshot.last_result =
            MAINTENANCE_AUTHORIZATION_RESULT_WAITING_SAFE;
        return;
    }

    if (!maintenance_context.snapshot.qualification_tracking)
    {
        maintenance_context.qualification_started_ms = now_ms;
        maintenance_context.snapshot.qualification_tracking = true;
        maintenance_context.snapshot.qualification_elapsed_ms = 0U;
        maintenance_context.snapshot.last_result =
            MAINTENANCE_AUTHORIZATION_RESULT_WAITING_SAFE;
        return;
    }

    maintenance_context.snapshot.qualification_elapsed_ms =
        now_ms - maintenance_context.qualification_started_ms;

    if (maintenance_context.snapshot.qualification_elapsed_ms <
        maintenance_context.configuration.qualification_ms)
    {
        return;
    }

    maintenance_context.authorization_started_ms = now_ms;
    maintenance_context.snapshot.authorization_elapsed_ms = 0U;
    maintenance_context.snapshot.qualification_tracking = false;
    maintenance_context.snapshot.update_session_seen =
        sample->update_session_active;
    maintenance_context.snapshot.authorized = true;
    maintenance_context.snapshot.state =
        MAINTENANCE_AUTHORIZATION_STATE_AUTHORIZED;
    maintenance_context.snapshot.last_result =
        MAINTENANCE_AUTHORIZATION_RESULT_AUTHORIZED;
    MaintenanceAuthorization_Increment(
        &maintenance_context.snapshot.authorization_count
    );
}

static void MaintenanceAuthorization_ProcessAuthorized(
    uint32_t now_ms,
    const MaintenanceAuthorizationSample *sample
)
{
    maintenance_context.snapshot.authorization_elapsed_ms =
        now_ms - maintenance_context.authorization_started_ms;

    if (!MaintenanceAuthorization_IsSafe(sample))
    {
        MaintenanceAuthorization_EnterWaitRelease(
            MAINTENANCE_AUTHORIZATION_RESULT_REVOKED,
            true
        );
        return;
    }

    if (sample->update_session_active)
    {
        maintenance_context.snapshot.update_session_seen = true;
    }
    else if (maintenance_context.snapshot.update_session_seen)
    {
        MaintenanceAuthorization_Increment(
            &maintenance_context.snapshot.session_completion_count
        );
        MaintenanceAuthorization_EnterWaitRelease(
            MAINTENANCE_AUTHORIZATION_RESULT_SESSION_COMPLETE,
            true
        );
        return;
    }

    if (maintenance_context.snapshot.authorization_elapsed_ms >=
        maintenance_context.configuration.authorization_window_ms)
    {
        MaintenanceAuthorization_Increment(
            &maintenance_context.snapshot.timeout_count
        );
        MaintenanceAuthorization_EnterWaitRelease(
            MAINTENANCE_AUTHORIZATION_RESULT_TIMEOUT,
            true
        );
    }
}

bool MaintenanceAuthorization_Init(
    const MaintenanceAuthorizationConfiguration *configuration
)
{
    const uint32_t previous_initialization_attempts =
        maintenance_context.snapshot.initialization_attempts;

    memset(&maintenance_context, 0, sizeof(maintenance_context));
    maintenance_context.snapshot.initialization_attempts =
        previous_initialization_attempts;
    MaintenanceAuthorization_Increment(
        &maintenance_context.snapshot.initialization_attempts
    );

    if (configuration == NULL)
    {
        maintenance_context.snapshot.last_result =
            MAINTENANCE_AUTHORIZATION_RESULT_INVALID_CONFIGURATION;
        return false;
    }

    maintenance_context.configuration = *configuration;
    maintenance_context.snapshot.input_available =
        configuration->input_available;
    maintenance_context.snapshot.debounce_ms = configuration->debounce_ms;
    maintenance_context.snapshot.qualification_ms =
        configuration->qualification_ms;
    maintenance_context.snapshot.authorization_window_ms =
        configuration->authorization_window_ms;

    if (configuration->input_available &&
        ((configuration->debounce_ms == 0U) ||
         (configuration->qualification_ms == 0U) ||
         (configuration->authorization_window_ms == 0U) ||
         (configuration->force_safe_standby == NULL)))
    {
        maintenance_context.snapshot.last_result =
            MAINTENANCE_AUTHORIZATION_RESULT_INVALID_CONFIGURATION;
        return false;
    }

    maintenance_context.snapshot.initialized = true;

    if (!configuration->input_available)
    {
        maintenance_context.snapshot.state =
            MAINTENANCE_AUTHORIZATION_STATE_DISABLED;
        maintenance_context.snapshot.last_result =
            MAINTENANCE_AUTHORIZATION_RESULT_INPUT_UNAVAILABLE;
        return true;
    }

    MaintenanceAuthorization_EnterLocked();
    return true;
}

void MaintenanceAuthorization_Process(
    uint32_t now_ms,
    const MaintenanceAuthorizationSample *sample
)
{
    if (!maintenance_context.snapshot.initialized)
    {
        return;
    }

    MaintenanceAuthorization_Increment(
        &maintenance_context.snapshot.process_count
    );

    if (!maintenance_context.snapshot.input_available)
    {
        maintenance_context.snapshot.raw_service_request = false;
        maintenance_context.snapshot.run_inhibited = false;
        maintenance_context.snapshot.authorized = false;
        return;
    }

    if (sample == NULL)
    {
        MaintenanceAuthorization_Increment(
            &maintenance_context.snapshot.invalid_sample_count
        );
        maintenance_context.snapshot.raw_service_request = true;
        maintenance_context.snapshot.run_inhibited = true;
        MaintenanceAuthorization_Increment(
            &maintenance_context.snapshot.safe_stop_request_count
        );
        if (!maintenance_context.configuration.force_safe_standby(
                maintenance_context.configuration.context))
        {
            MaintenanceAuthorization_Increment(
                &maintenance_context.snapshot.safe_stop_failure_count
            );
        }
        MaintenanceAuthorization_EnterWaitRelease(
            MAINTENANCE_AUTHORIZATION_RESULT_INVALID_SAMPLE,
            maintenance_context.snapshot.authorized
        );
        return;
    }

    maintenance_context.snapshot.raw_service_request =
        sample->raw_service_request;

    switch (maintenance_context.snapshot.state)
    {
        case MAINTENANCE_AUTHORIZATION_STATE_LOCKED:
            MaintenanceAuthorization_ProcessLocked(now_ms, sample);
            break;

        case MAINTENANCE_AUTHORIZATION_STATE_DEBOUNCING:
            if (!sample->raw_service_request)
            {
                MaintenanceAuthorization_EnterLocked();
                break;
            }

            maintenance_context.snapshot.run_inhibited = true;
            maintenance_context.snapshot.debounce_elapsed_ms =
                now_ms - maintenance_context.debounce_started_ms;

            if (maintenance_context.snapshot.debounce_elapsed_ms >=
                maintenance_context.configuration.debounce_ms)
            {
                maintenance_context.snapshot.state =
                    MAINTENANCE_AUTHORIZATION_STATE_QUALIFYING;
                MaintenanceAuthorization_ProcessQualifying(now_ms, sample);
            }
            break;

        case MAINTENANCE_AUTHORIZATION_STATE_QUALIFYING:
            if (!sample->raw_service_request)
            {
                MaintenanceAuthorization_EnterLocked();
                break;
            }

            maintenance_context.snapshot.run_inhibited = true;
            MaintenanceAuthorization_ProcessQualifying(now_ms, sample);
            break;

        case MAINTENANCE_AUTHORIZATION_STATE_AUTHORIZED:
            maintenance_context.snapshot.run_inhibited = true;
            MaintenanceAuthorization_ProcessAuthorized(now_ms, sample);
            break;

        case MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE:
            maintenance_context.snapshot.run_inhibited = true;
            maintenance_context.snapshot.authorized = false;
            if (!sample->raw_service_request)
            {
                MaintenanceAuthorization_EnterLocked();
            }
            break;

        case MAINTENANCE_AUTHORIZATION_STATE_DISABLED:
        default:
            maintenance_context.snapshot.authorized = false;
            maintenance_context.snapshot.run_inhibited = false;
            break;
    }
}

bool MaintenanceAuthorization_IsAuthorized(void)
{
    return
        maintenance_context.snapshot.initialized &&
        maintenance_context.snapshot.authorized;
}

bool MaintenanceAuthorization_IsRunInhibited(void)
{
    return
        maintenance_context.snapshot.initialized &&
        maintenance_context.snapshot.run_inhibited;
}

void MaintenanceAuthorization_Revoke(void)
{
    if (!maintenance_context.snapshot.initialized ||
        !maintenance_context.snapshot.input_available ||
        (maintenance_context.snapshot.state ==
            MAINTENANCE_AUTHORIZATION_STATE_LOCKED) ||
        (maintenance_context.snapshot.state ==
            MAINTENANCE_AUTHORIZATION_STATE_DISABLED))
    {
        return;
    }

    MaintenanceAuthorization_EnterWaitRelease(
        MAINTENANCE_AUTHORIZATION_RESULT_REVOKED,
        true
    );
}

bool MaintenanceAuthorization_GetSnapshot(
    MaintenanceAuthorizationSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = maintenance_context.snapshot;
    return true;
}

const char *MaintenanceAuthorization_StateToString(
    MaintenanceAuthorizationState state
)
{
    switch (state)
    {
        case MAINTENANCE_AUTHORIZATION_STATE_DISABLED:
            return "DISABLED";
        case MAINTENANCE_AUTHORIZATION_STATE_LOCKED:
            return "LOCKED";
        case MAINTENANCE_AUTHORIZATION_STATE_DEBOUNCING:
            return "DEBOUNCING";
        case MAINTENANCE_AUTHORIZATION_STATE_QUALIFYING:
            return "QUALIFYING";
        case MAINTENANCE_AUTHORIZATION_STATE_AUTHORIZED:
            return "AUTHORIZED";
        case MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE:
            return "WAIT_RELEASE";
        default:
            return "UNKNOWN";
    }
}

const char *MaintenanceAuthorization_ResultToString(
    MaintenanceAuthorizationResult result
)
{
    switch (result)
    {
        case MAINTENANCE_AUTHORIZATION_RESULT_NONE:
            return "NONE";
        case MAINTENANCE_AUTHORIZATION_RESULT_INPUT_UNAVAILABLE:
            return "INPUT_UNAVAILABLE";
        case MAINTENANCE_AUTHORIZATION_RESULT_LOCKED:
            return "LOCKED";
        case MAINTENANCE_AUTHORIZATION_RESULT_DEBOUNCING:
            return "DEBOUNCING";
        case MAINTENANCE_AUTHORIZATION_RESULT_WAITING_SAFE:
            return "WAITING_SAFE";
        case MAINTENANCE_AUTHORIZATION_RESULT_AUTHORIZED:
            return "AUTHORIZED";
        case MAINTENANCE_AUTHORIZATION_RESULT_REVOKED:
            return "REVOKED";
        case MAINTENANCE_AUTHORIZATION_RESULT_TIMEOUT:
            return "TIMEOUT";
        case MAINTENANCE_AUTHORIZATION_RESULT_SESSION_COMPLETE:
            return "SESSION_COMPLETE";
        case MAINTENANCE_AUTHORIZATION_RESULT_SAFE_STOP_FAILED:
            return "SAFE_STOP_FAILED";
        case MAINTENANCE_AUTHORIZATION_RESULT_INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case MAINTENANCE_AUTHORIZATION_RESULT_INVALID_SAMPLE:
            return "INVALID_SAMPLE";
        default:
            return "UNKNOWN";
    }
}
