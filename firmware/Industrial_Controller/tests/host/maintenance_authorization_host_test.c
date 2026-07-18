/**
 * @file maintenance_authorization_host_test.c
 * @brief Exercises physical maintenance qualification and fail-closed paths.
 */

#include "maintenance_authorization.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t assertion_count;
static uint32_t callback_count;
static bool callback_succeeds;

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

static bool ForceSafeStandby(void *context)
{
    (void)context;
    callback_count++;
    return callback_succeeds;
}

static MaintenanceAuthorizationConfiguration Configuration(
    bool available
)
{
    const MaintenanceAuthorizationConfiguration configuration =
    {
        .input_available = available,
        .debounce_ms = 50U,
        .qualification_ms = 2000U,
        .authorization_window_ms = 300000U,
        .force_safe_standby = ForceSafeStandby,
        .context = NULL
    };
    return configuration;
}

static MaintenanceAuthorizationSample HealthySample(void)
{
    const MaintenanceAuthorizationSample sample =
    {
        .raw_service_request = true,
        .standby = true,
        .no_active_fault = true,
        .pwm_safe = true,
        .digital_outputs_safe = true,
        .control_lease_inactive = true,
        .update_stack_ready = true,
        .update_session_active = false,
        .watchdog_refresh_enabled = true
    };
    return sample;
}

static MaintenanceAuthorizationSnapshot Snapshot(void)
{
    MaintenanceAuthorizationSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    if (!MaintenanceAuthorization_GetSnapshot(&snapshot))
    {
        (void)fprintf(stderr, "Snapshot unavailable\n");
    }
    return snapshot;
}

static void ResetCallback(bool succeeds)
{
    callback_count = 0U;
    callback_succeeds = succeeds;
}

static void ReachAuthorized(
    uint32_t start_ms,
    MaintenanceAuthorizationSample *sample
)
{
    MaintenanceAuthorization_Process(start_ms, sample);
    MaintenanceAuthorization_Process(start_ms + 50U, sample);
    MaintenanceAuthorization_Process(start_ms + 2050U, sample);
}

static bool TestUnavailableAndInvalidConfiguration(void)
{
    MaintenanceAuthorizationConfiguration configuration =
        Configuration(false);
    MaintenanceAuthorizationSample sample = HealthySample();

    ResetCallback(true);
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    MaintenanceAuthorization_Process(0U, &sample);
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_DISABLED);
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_INPUT_UNAVAILABLE);
    EXPECT(!MaintenanceAuthorization_IsAuthorized());
    EXPECT(!MaintenanceAuthorization_IsRunInhibited());
    EXPECT(callback_count == 0U);

    configuration = Configuration(true);
    configuration.force_safe_standby = NULL;
    EXPECT(!MaintenanceAuthorization_Init(&configuration));
    EXPECT(!Snapshot().initialized);
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_INVALID_CONFIGURATION);
    EXPECT(!MaintenanceAuthorization_Init(NULL));
    return true;
}

static bool TestExactDebounceQualificationAndTimeout(void)
{
    const MaintenanceAuthorizationConfiguration configuration =
        Configuration(true);
    MaintenanceAuthorizationSample sample = HealthySample();

    ResetCallback(true);
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    MaintenanceAuthorization_Process(100U, &sample);
    EXPECT(MaintenanceAuthorization_IsRunInhibited());
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_DEBOUNCING);
    EXPECT(callback_count == 0U);

    MaintenanceAuthorization_Process(149U, &sample);
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_DEBOUNCING);
    MaintenanceAuthorization_Process(150U, &sample);
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_QUALIFYING);
    EXPECT(Snapshot().qualification_tracking);
    MaintenanceAuthorization_Process(2149U, &sample);
    EXPECT(!MaintenanceAuthorization_IsAuthorized());
    MaintenanceAuthorization_Process(2150U, &sample);
    EXPECT(MaintenanceAuthorization_IsAuthorized());
    EXPECT(Snapshot().authorization_count == 1U);

    sample.raw_service_request = false;
    MaintenanceAuthorization_Process(2151U, &sample);
    EXPECT(MaintenanceAuthorization_IsAuthorized());
    EXPECT(MaintenanceAuthorization_IsRunInhibited());
    MaintenanceAuthorization_Process(302149U, &sample);
    EXPECT(MaintenanceAuthorization_IsAuthorized());
    MaintenanceAuthorization_Process(302150U, &sample);
    EXPECT(!MaintenanceAuthorization_IsAuthorized());
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE);
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_TIMEOUT);
    EXPECT(Snapshot().timeout_count == 1U);
    MaintenanceAuthorization_Process(302151U, &sample);
    EXPECT(!MaintenanceAuthorization_IsRunInhibited());
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_LOCKED);
    return true;
}

static bool TestImmediateSafeStopAndFailure(void)
{
    const MaintenanceAuthorizationConfiguration configuration =
        Configuration(true);
    MaintenanceAuthorizationSample sample = HealthySample();

    sample.standby = false;
    sample.pwm_safe = false;
    sample.digital_outputs_safe = false;
    ResetCallback(true);
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    MaintenanceAuthorization_Process(0U, &sample);
    EXPECT(callback_count == 1U);
    EXPECT(MaintenanceAuthorization_IsRunInhibited());
    EXPECT(Snapshot().safe_stop_request_count == 1U);

    ResetCallback(false);
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    MaintenanceAuthorization_Process(0U, &sample);
    EXPECT(callback_count == 1U);
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE);
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_SAFE_STOP_FAILED);
    EXPECT(!MaintenanceAuthorization_IsAuthorized());
    EXPECT(MaintenanceAuthorization_IsRunInhibited());
    return true;
}

static bool TestQualificationHealthGates(void)
{
    const MaintenanceAuthorizationConfiguration configuration =
        Configuration(true);

    for (uint8_t gate = 0U; gate < 7U; gate++)
    {
        MaintenanceAuthorizationSample sample = HealthySample();
        bool *fields[] =
        {
            &sample.standby,
            &sample.no_active_fault,
            &sample.pwm_safe,
            &sample.digital_outputs_safe,
            &sample.control_lease_inactive,
            &sample.update_stack_ready,
            &sample.watchdog_refresh_enabled
        };

        ResetCallback(true);
        EXPECT(MaintenanceAuthorization_Init(&configuration));
        MaintenanceAuthorization_Process(0U, &sample);
        MaintenanceAuthorization_Process(50U, &sample);
        MaintenanceAuthorization_Process(1049U, &sample);
        *fields[gate] = false;
        MaintenanceAuthorization_Process(1050U, &sample);
        EXPECT(!MaintenanceAuthorization_IsAuthorized());
        EXPECT(!Snapshot().qualification_tracking);
        *fields[gate] = true;
        MaintenanceAuthorization_Process(1051U, &sample);
        MaintenanceAuthorization_Process(3050U, &sample);
        EXPECT(!MaintenanceAuthorization_IsAuthorized());
        MaintenanceAuthorization_Process(3051U, &sample);
        EXPECT(MaintenanceAuthorization_IsAuthorized());
        EXPECT(Snapshot().qualification_reset_count == 1U);
    }
    return true;
}

static bool TestAuthorizedUnsafeGates(void)
{
    const MaintenanceAuthorizationConfiguration configuration =
        Configuration(true);

    for (uint8_t gate = 0U; gate < 7U; gate++)
    {
        MaintenanceAuthorizationSample sample = HealthySample();
        bool *fields[] =
        {
            &sample.standby,
            &sample.no_active_fault,
            &sample.pwm_safe,
            &sample.digital_outputs_safe,
            &sample.control_lease_inactive,
            &sample.update_stack_ready,
            &sample.watchdog_refresh_enabled
        };

        ResetCallback(true);
        EXPECT(MaintenanceAuthorization_Init(&configuration));
        ReachAuthorized(0U, &sample);
        EXPECT(MaintenanceAuthorization_IsAuthorized());
        sample.raw_service_request = false;
        *fields[gate] = false;
        MaintenanceAuthorization_Process(2051U, &sample);
        EXPECT(!MaintenanceAuthorization_IsAuthorized());
        EXPECT(MaintenanceAuthorization_IsRunInhibited());
        EXPECT(Snapshot().last_result ==
               MAINTENANCE_AUTHORIZATION_RESULT_REVOKED);
    }
    return true;
}

static bool TestSessionCompletionExplicitRevokeAndRelease(void)
{
    const MaintenanceAuthorizationConfiguration configuration =
        Configuration(true);
    MaintenanceAuthorizationSample sample = HealthySample();

    ResetCallback(true);
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    ReachAuthorized(0U, &sample);
    MaintenanceAuthorization_Process(2051U, &sample);
    EXPECT(MaintenanceAuthorization_IsAuthorized());
    sample.update_session_active = true;
    MaintenanceAuthorization_Process(2052U, &sample);
    EXPECT(Snapshot().update_session_seen);
    sample.update_session_active = false;
    MaintenanceAuthorization_Process(2053U, &sample);
    EXPECT(!MaintenanceAuthorization_IsAuthorized());
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_SESSION_COMPLETE);
    EXPECT(Snapshot().session_completion_count == 1U);

    MaintenanceAuthorization_Process(500000U, &sample);
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE);
    sample.raw_service_request = false;
    MaintenanceAuthorization_Process(500001U, &sample);
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_LOCKED);

    sample = HealthySample();
    ReachAuthorized(500002U, &sample);
    EXPECT(MaintenanceAuthorization_IsAuthorized());
    MaintenanceAuthorization_Revoke();
    EXPECT(!MaintenanceAuthorization_IsAuthorized());
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_REVOKED);
    return true;
}

static bool TestInvalidSampleAndTickWrap(void)
{
    MaintenanceAuthorizationConfiguration configuration =
        Configuration(true);
    MaintenanceAuthorizationSample sample = HealthySample();

    ResetCallback(true);
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    MaintenanceAuthorization_Process(0U, NULL);
    EXPECT(Snapshot().state ==
           MAINTENANCE_AUTHORIZATION_STATE_WAIT_RELEASE);
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_INVALID_SAMPLE);
    EXPECT(MaintenanceAuthorization_IsRunInhibited());

    configuration.debounce_ms = 2U;
    configuration.qualification_ms = 2U;
    configuration.authorization_window_ms = 4U;
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    MaintenanceAuthorization_Process(UINT32_MAX - 5U, &sample);
    MaintenanceAuthorization_Process(UINT32_MAX - 3U, &sample);
    MaintenanceAuthorization_Process(UINT32_MAX - 1U, &sample);
    EXPECT(MaintenanceAuthorization_IsAuthorized());
    MaintenanceAuthorization_Process(2U, &sample);
    EXPECT(!MaintenanceAuthorization_IsAuthorized());
    EXPECT(Snapshot().last_result ==
           MAINTENANCE_AUTHORIZATION_RESULT_TIMEOUT);
    return true;
}

static bool TestCounterSaturationAndStrings(void)
{
    const MaintenanceAuthorizationConfiguration configuration =
        Configuration(true);
    MaintenanceAuthorizationSample sample = HealthySample();

    ResetCallback(false);
    EXPECT(MaintenanceAuthorization_Init(&configuration));
    for (uint8_t iteration = 0U; iteration < 4U; iteration++)
    {
        sample.raw_service_request = true;
        sample.standby = false;
        MaintenanceAuthorization_Process(iteration * 2U, &sample);
        sample.raw_service_request = false;
        MaintenanceAuthorization_Process(iteration * 2U + 1U, &sample);
    }
    EXPECT(Snapshot().process_count == 2U);
    EXPECT(Snapshot().assertion_count == 2U);
    EXPECT(Snapshot().safe_stop_failure_count == 2U);
    EXPECT(strcmp(
        MaintenanceAuthorization_StateToString(
            MAINTENANCE_AUTHORIZATION_STATE_AUTHORIZED),
        "AUTHORIZED") == 0);
    EXPECT(strcmp(
        MaintenanceAuthorization_ResultToString(
            MAINTENANCE_AUTHORIZATION_RESULT_SAFE_STOP_FAILED),
        "SAFE_STOP_FAILED") == 0);
    EXPECT(!MaintenanceAuthorization_GetSnapshot(NULL));
    return true;
}

static bool Run(const char *name, bool (*test_function)(void))
{
    const bool passed = test_function();
    (void)printf("%s: %s\n", name, passed ? "PASS" : "FAIL");
    return passed;
}

int main(void)
{
    bool passed = true;
    passed = Run("unavailable_invalid", TestUnavailableAndInvalidConfiguration) && passed;
    passed = Run("exact_timing", TestExactDebounceQualificationAndTimeout) && passed;
    passed = Run("safe_stop", TestImmediateSafeStopAndFailure) && passed;
    passed = Run("qualification_gates", TestQualificationHealthGates) && passed;
    passed = Run("authorized_gates", TestAuthorizedUnsafeGates) && passed;
    passed = Run("session_revoke", TestSessionCompletionExplicitRevokeAndRelease) && passed;
    passed = Run("invalid_wrap", TestInvalidSampleAndTickWrap) && passed;
    passed = Run("counter_strings", TestCounterSaturationAndStrings) && passed;
    (void)printf("SUMMARY assertions=%lu result=%s\n",
                 (unsigned long)assertion_count,
                 passed ? "PASS" : "FAIL");
    return passed ? 0 : 1;
}
