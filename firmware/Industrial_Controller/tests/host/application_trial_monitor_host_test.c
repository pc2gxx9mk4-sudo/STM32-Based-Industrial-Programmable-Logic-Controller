/**
 * @file application_trial_monitor_host_test.c
 * @brief Exercises safe-STANDBY trial confirmation timing and failure gates.
 */

#include "application_trial_monitor.h"

#include "boot_policy.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t assertion_count;
static uint32_t store_calls;
static bool store_succeeds;
static BootMetadata stored_metadata;

#define EXPECT(condition)                                                    \
    do                                                                       \
    {                                                                        \
        assertion_count++;                                                   \
        if (!(condition))                                                    \
        {                                                                    \
            (void)fprintf(stderr,                                            \
                          "FAIL %s:%d: %s\n",                              \
                          __FILE__,                                          \
                          __LINE__,                                          \
                          #condition);                                       \
            return false;                                                    \
        }                                                                    \
    } while (0)

static BootImageIdentity Identity(uint32_t release_counter, uint8_t seed)
{
    BootImageIdentity identity;
    memset(&identity, 0, sizeof(identity));
    identity.product_id = 1U;
    identity.release_counter = release_counter;
    identity.image_length = 8192U + release_counter;
    identity.image_crc32 = 0xA55A0000UL ^ release_counter;
    for (size_t index = 0U; index < sizeof(identity.image_sha256); index++)
    {
        identity.image_sha256[index] = (uint8_t)(seed + index);
    }
    return identity;
}

static BootMetadata TrialMetadata(void)
{
    const BootImageIdentity confirmed = Identity(4U, 0x10U);
    const BootImageIdentity candidate = Identity(5U, 0x50U);
    BootMetadata factory;
    BootMetadata pending;
    BootMetadata installing;
    BootMetadata trial;

    memset(&trial, 0, sizeof(trial));
    if ((BootPolicy_CreateFactoryConfirmed(&confirmed, &factory) !=
         BOOT_POLICY_RESULT_SUCCESS) ||
        (BootPolicy_RequestInstall(&factory,
                                   &candidate,
                                   BOOT_CANDIDATE_SLOT_A,
                                   7U,
                                   &pending) != BOOT_POLICY_RESULT_SUCCESS) ||
        (BootPolicy_RecordRecoveryVerified(&pending, &installing) !=
         BOOT_POLICY_RESULT_SUCCESS) ||
        (BootPolicy_RecordInstallComplete(&installing, &candidate, &trial) !=
         BOOT_POLICY_RESULT_SUCCESS))
    {
        (void)fprintf(stderr, "Unable to create trial fixture\n");
    }
    return trial;
}

static bool StoreMetadata(const BootMetadata *metadata, void *context)
{
    (void)context;
    store_calls++;
    if (metadata != NULL)
    {
        stored_metadata = *metadata;
    }
    return store_succeeds;
}

static ApplicationTrialMonitorConfiguration Configuration(void)
{
    const ApplicationTrialMonitorConfiguration configuration =
    {
        .product_id = 1U,
        .release_counter = 5U,
        .store = StoreMetadata,
        .context = NULL
    };
    return configuration;
}

static ApplicationTrialHealthSample HealthySample(void)
{
    const ApplicationTrialHealthSample sample =
    {
        .standby = true,
        .no_active_fault = true,
        .pwm_safe = true,
        .digital_outputs_safe = true,
        .required_modules_ready = true,
        .safety_input_inactive = true,
        .watchdog_refresh_enabled = true
    };
    return sample;
}

static ApplicationTrialMonitorSnapshot Snapshot(void)
{
    ApplicationTrialMonitorSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    if (!ApplicationTrialMonitor_GetSnapshot(&snapshot))
    {
        (void)fprintf(stderr, "Snapshot failed\n");
    }
    return snapshot;
}

static void ResetStore(bool succeeds)
{
    store_calls = 0U;
    store_succeeds = succeeds;
    memset(&stored_metadata, 0, sizeof(stored_metadata));
}

static bool TestEnablementPolicy(void)
{
    BootMetadata trial = TrialMetadata();
    ApplicationTrialMonitorConfiguration configuration = Configuration();

    ResetStore(true);
    EXPECT(ApplicationTrialMonitor_Init(&configuration, NULL));
    EXPECT(Snapshot().state == APPLICATION_TRIAL_STATE_DISABLED);
    EXPECT(Snapshot().last_result == APPLICATION_TRIAL_RESULT_NOT_TRIAL);

    BootMetadata confirmed;
    EXPECT(BootPolicy_CreateFactoryConfirmed(
        &trial.confirmed_image,
        &confirmed) == BOOT_POLICY_RESULT_SUCCESS);
    EXPECT(ApplicationTrialMonitor_Init(&configuration, &confirmed));
    EXPECT(!Snapshot().enabled);

    configuration.release_counter++;
    EXPECT(!ApplicationTrialMonitor_Init(&configuration, &trial));
    EXPECT(Snapshot().last_result ==
           APPLICATION_TRIAL_RESULT_IMAGE_MISMATCH);

    configuration = Configuration();
    BootMetadata invalid = trial;
    invalid.trial_attempts = BOOT_POLICY_TRIAL_ATTEMPT_LIMIT + 1U;
    EXPECT(!ApplicationTrialMonitor_Init(&configuration, &invalid));
    EXPECT(Snapshot().last_result ==
           APPLICATION_TRIAL_RESULT_INVALID_METADATA);

    configuration.store = NULL;
    EXPECT(!ApplicationTrialMonitor_Init(&configuration, &trial));
    EXPECT(Snapshot().last_result ==
           APPLICATION_TRIAL_RESULT_INVALID_CONFIGURATION);
    return true;
}

static bool TestExactBoundaryAndOneShot(void)
{
    const BootMetadata trial = TrialMetadata();
    const ApplicationTrialMonitorConfiguration configuration = Configuration();
    const ApplicationTrialHealthSample healthy = HealthySample();

    ResetStore(true);
    EXPECT(ApplicationTrialMonitor_Init(&configuration, &trial));
    ApplicationTrialMonitor_Process(1000U, &healthy);
    ApplicationTrialMonitor_Process(10999U, &healthy);
    EXPECT(store_calls == 0U);
    EXPECT(Snapshot().last_healthy_duration_ms == 9999U);
    ApplicationTrialMonitor_Process(11000U, &healthy);
    EXPECT(store_calls == 1U);
    EXPECT(Snapshot().state == APPLICATION_TRIAL_STATE_CONFIRMED);
    EXPECT(Snapshot().last_result ==
           APPLICATION_TRIAL_RESULT_CONFIRMATION_STORED);
    EXPECT(stored_metadata.state == BOOT_METADATA_STATE_CONFIRMED);
    EXPECT(stored_metadata.active_release_counter == 5U);
    EXPECT(BootPolicy_ImageIdentityIsEqual(
        &stored_metadata.confirmed_image,
        &trial.candidate_image));
    ApplicationTrialMonitor_Process(UINT32_MAX, &healthy);
    EXPECT(store_calls == 1U);
    return true;
}

static bool TestEveryHealthGateResetsInterval(void)
{
    const BootMetadata trial = TrialMetadata();
    const ApplicationTrialMonitorConfiguration configuration = Configuration();
    const ApplicationTrialHealthSample healthy = HealthySample();

    for (uint8_t gate = 0U; gate < 7U; gate++)
    {
        ApplicationTrialHealthSample unhealthy = healthy;
        bool *fields[] =
        {
            &unhealthy.standby,
            &unhealthy.no_active_fault,
            &unhealthy.pwm_safe,
            &unhealthy.digital_outputs_safe,
            &unhealthy.required_modules_ready,
            &unhealthy.safety_input_inactive,
            &unhealthy.watchdog_refresh_enabled
        };
        *fields[gate] = false;
        ResetStore(true);
        EXPECT(ApplicationTrialMonitor_Init(&configuration, &trial));
        ApplicationTrialMonitor_Process(0U, &healthy);
        ApplicationTrialMonitor_Process(9999U, &unhealthy);
        ApplicationTrialMonitor_Process(10000U, &healthy);
        EXPECT(store_calls == 0U);
        EXPECT(Snapshot().health_resets == 1U);
        ApplicationTrialMonitor_Process(20000U, &healthy);
        EXPECT(store_calls == 1U);
    }

    ResetStore(true);
    EXPECT(ApplicationTrialMonitor_Init(&configuration, &trial));
    ApplicationTrialMonitor_Process(0U, NULL);
    EXPECT(Snapshot().state == APPLICATION_TRIAL_STATE_WAITING_HEALTH);
    EXPECT(store_calls == 0U);
    return true;
}

static bool TestTickWrapAndStoreFailure(void)
{
    const BootMetadata trial = TrialMetadata();
    const ApplicationTrialMonitorConfiguration configuration = Configuration();
    const ApplicationTrialHealthSample healthy = HealthySample();

    ResetStore(true);
    EXPECT(ApplicationTrialMonitor_Init(&configuration, &trial));
    ApplicationTrialMonitor_Process(UINT32_MAX - 5000U, &healthy);
    ApplicationTrialMonitor_Process(4998U, &healthy);
    EXPECT(store_calls == 0U);
    ApplicationTrialMonitor_Process(4999U, &healthy);
    EXPECT(store_calls == 1U);

    ResetStore(false);
    EXPECT(ApplicationTrialMonitor_Init(&configuration, &trial));
    ApplicationTrialMonitor_Process(0U, &healthy);
    ApplicationTrialMonitor_Process(10000U, &healthy);
    EXPECT(store_calls == 1U);
    EXPECT(Snapshot().state == APPLICATION_TRIAL_STATE_FAILED);
    EXPECT(Snapshot().last_result == APPLICATION_TRIAL_RESULT_STORE_FAILURE);
    ApplicationTrialMonitor_Process(20000U, &healthy);
    EXPECT(store_calls == 1U);
    return true;
}

int main(void)
{
    if (!TestEnablementPolicy() ||
        !TestExactBoundaryAndOneShot() ||
        !TestEveryHealthGateResetsInterval() ||
        !TestTickWrapAndStoreFailure())
    {
        return 1;
    }

    (void)printf("PASS application_trial_monitor assertions=%lu\n",
                 (unsigned long)assertion_count);
    return 0;
}
