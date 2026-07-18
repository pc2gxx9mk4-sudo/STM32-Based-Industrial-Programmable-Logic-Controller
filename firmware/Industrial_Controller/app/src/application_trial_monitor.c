/**
 * @file application_trial_monitor.c
 * @brief Implements non-blocking safe-STANDBY trial confirmation.
 */

#include "application_trial_monitor.h"

#include "boot_policy.h"

#include <limits.h>
#include <string.h>

#ifndef APPLICATION_TRIAL_MONITOR_COUNTER_MAX
#define APPLICATION_TRIAL_MONITOR_COUNTER_MAX UINT32_MAX
#endif

static ApplicationTrialMonitorConfiguration trial_configuration;
static ApplicationTrialMonitorSnapshot trial_snapshot;
static BootMetadata trial_metadata;

static void ApplicationTrialMonitor_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)APPLICATION_TRIAL_MONITOR_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static bool ApplicationTrialMonitor_ConfigurationIsValid(
    const ApplicationTrialMonitorConfiguration *configuration
)
{
    return (configuration != NULL) &&
           (configuration->product_id != 0U) &&
           (configuration->release_counter != 0U) &&
           (configuration->store != NULL);
}

bool ApplicationTrialMonitor_Init(
    const ApplicationTrialMonitorConfiguration *configuration,
    const BootMetadata *metadata
)
{
    memset(&trial_configuration, 0, sizeof(trial_configuration));
    memset(&trial_snapshot, 0, sizeof(trial_snapshot));
    memset(&trial_metadata, 0, sizeof(trial_metadata));
    trial_snapshot.initialized = true;
    trial_snapshot.state = APPLICATION_TRIAL_STATE_DISABLED;

    if (!ApplicationTrialMonitor_ConfigurationIsValid(configuration))
    {
        trial_snapshot.last_result =
            APPLICATION_TRIAL_RESULT_INVALID_CONFIGURATION;
        return false;
    }
    trial_configuration = *configuration;

    if (metadata == NULL)
    {
        trial_snapshot.last_result = APPLICATION_TRIAL_RESULT_NOT_TRIAL;
        return true;
    }
    if (!BootPolicy_MetadataIsValid(metadata))
    {
        trial_snapshot.last_result =
            APPLICATION_TRIAL_RESULT_INVALID_METADATA;
        return false;
    }
    if (metadata->state != BOOT_METADATA_STATE_TRIAL)
    {
        trial_snapshot.last_result = APPLICATION_TRIAL_RESULT_NOT_TRIAL;
        return true;
    }
    if ((metadata->candidate_image.product_id !=
         configuration->product_id) ||
        (metadata->candidate_image.release_counter !=
         configuration->release_counter))
    {
        trial_snapshot.last_result =
            APPLICATION_TRIAL_RESULT_IMAGE_MISMATCH;
        return false;
    }

    trial_metadata = *metadata;
    trial_snapshot.enabled = true;
    trial_snapshot.state = APPLICATION_TRIAL_STATE_WAITING_HEALTH;
    trial_snapshot.last_result = APPLICATION_TRIAL_RESULT_WAITING;
    return true;
}

static bool ApplicationTrialMonitor_IsHealthy(
    const ApplicationTrialHealthSample *sample
)
{
    return (sample != NULL) && sample->standby &&
           sample->no_active_fault && sample->pwm_safe &&
           sample->digital_outputs_safe &&
           sample->required_modules_ready &&
           sample->safety_input_inactive &&
           sample->watchdog_refresh_enabled;
}

void ApplicationTrialMonitor_Process(
    uint32_t now_ms,
    const ApplicationTrialHealthSample *sample
)
{
    ApplicationTrialMonitor_Increment(&trial_snapshot.process_calls);

    if (!trial_snapshot.enabled ||
        (trial_snapshot.state == APPLICATION_TRIAL_STATE_CONFIRMED) ||
        (trial_snapshot.state == APPLICATION_TRIAL_STATE_FAILED))
    {
        return;
    }

    if (!ApplicationTrialMonitor_IsHealthy(sample))
    {
        ApplicationTrialMonitor_Increment(&trial_snapshot.unhealthy_samples);
        if (trial_snapshot.health_tracking)
        {
            ApplicationTrialMonitor_Increment(&trial_snapshot.health_resets);
        }
        trial_snapshot.health_tracking = false;
        trial_snapshot.last_healthy_duration_ms = 0U;
        trial_snapshot.state = APPLICATION_TRIAL_STATE_WAITING_HEALTH;
        return;
    }

    ApplicationTrialMonitor_Increment(&trial_snapshot.healthy_samples);
    if (!trial_snapshot.health_tracking)
    {
        trial_snapshot.health_tracking = true;
        trial_snapshot.health_start_ms = now_ms;
        trial_snapshot.last_healthy_duration_ms = 0U;
        trial_snapshot.state = APPLICATION_TRIAL_STATE_QUALIFYING;
        return;
    }

    trial_snapshot.last_healthy_duration_ms =
        now_ms - trial_snapshot.health_start_ms;
    if (trial_snapshot.last_healthy_duration_ms <
        APPLICATION_TRIAL_HEALTH_INTERVAL_MS)
    {
        return;
    }

    BootMetadata confirmed;
    ApplicationTrialMonitor_Increment(&trial_snapshot.confirmation_attempts);
    if (BootPolicy_ConfirmTrial(
            &trial_metadata,
            &trial_metadata.candidate_image,
            &confirmed) != BOOT_POLICY_RESULT_SUCCESS)
    {
        trial_snapshot.enabled = false;
        trial_snapshot.state = APPLICATION_TRIAL_STATE_FAILED;
        trial_snapshot.last_result =
            APPLICATION_TRIAL_RESULT_POLICY_FAILURE;
        return;
    }

    if (!trial_configuration.store(&confirmed, trial_configuration.context))
    {
        ApplicationTrialMonitor_Increment(&trial_snapshot.store_failures);
        trial_snapshot.enabled = false;
        trial_snapshot.state = APPLICATION_TRIAL_STATE_FAILED;
        trial_snapshot.last_result = APPLICATION_TRIAL_RESULT_STORE_FAILURE;
        return;
    }

    trial_metadata = confirmed;
    trial_snapshot.enabled = false;
    trial_snapshot.health_tracking = false;
    trial_snapshot.state = APPLICATION_TRIAL_STATE_CONFIRMED;
    trial_snapshot.last_result =
        APPLICATION_TRIAL_RESULT_CONFIRMATION_STORED;
    ApplicationTrialMonitor_Increment(
        &trial_snapshot.successful_confirmations
    );
}

bool ApplicationTrialMonitor_GetSnapshot(
    ApplicationTrialMonitorSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = trial_snapshot;
    return true;
}

const char *ApplicationTrialMonitor_StateToString(
    ApplicationTrialMonitorState state
)
{
    switch (state)
    {
        case APPLICATION_TRIAL_STATE_DISABLED:
            return "DISABLED";
        case APPLICATION_TRIAL_STATE_WAITING_HEALTH:
            return "WAITING_HEALTH";
        case APPLICATION_TRIAL_STATE_QUALIFYING:
            return "QUALIFYING";
        case APPLICATION_TRIAL_STATE_CONFIRMED:
            return "CONFIRMED";
        case APPLICATION_TRIAL_STATE_FAILED:
            return "FAILED";
        default:
            return "UNKNOWN";
    }
}

const char *ApplicationTrialMonitor_ResultToString(
    ApplicationTrialMonitorResult result
)
{
    switch (result)
    {
        case APPLICATION_TRIAL_RESULT_NONE:
            return "NONE";
        case APPLICATION_TRIAL_RESULT_NOT_TRIAL:
            return "NOT_TRIAL";
        case APPLICATION_TRIAL_RESULT_WAITING:
            return "WAITING";
        case APPLICATION_TRIAL_RESULT_CONFIRMATION_STORED:
            return "CONFIRMATION_STORED";
        case APPLICATION_TRIAL_RESULT_INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case APPLICATION_TRIAL_RESULT_INVALID_METADATA:
            return "INVALID_METADATA";
        case APPLICATION_TRIAL_RESULT_IMAGE_MISMATCH:
            return "IMAGE_MISMATCH";
        case APPLICATION_TRIAL_RESULT_POLICY_FAILURE:
            return "POLICY_FAILURE";
        case APPLICATION_TRIAL_RESULT_STORE_FAILURE:
            return "STORE_FAILURE";
        default:
            return "UNKNOWN";
    }
}
