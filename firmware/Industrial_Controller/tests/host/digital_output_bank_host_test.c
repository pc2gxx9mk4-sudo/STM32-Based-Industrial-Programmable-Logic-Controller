/**
 * @file digital_output_bank_host_test.c
 * @brief Host-unit coverage for bounded fail-safe digital outputs.
 */

#include "digital_output_bank.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_EVENT_CAPACITY       128U
#define HOST_INVALID_CHANNEL      UINT8_MAX

typedef enum
{
    HOST_EVENT_WRITE = 0,
    HOST_EVENT_ENABLE,
    HOST_EVENT_FAULT_READ
} HostEventType;

typedef struct
{
    HostEventType type;
    uint8_t channel;
    bool value;
} HostEvent;

typedef struct
{
    bool channel_level[DIGITAL_OUTPUT_BANK_MAX_CHANNELS];
    bool driver_enabled;
    bool fault_active;
    bool fault_read_succeeds;
    uint8_t failed_write_channel;
    bool failed_write_value;
    uint32_t failed_write_attempts_remaining;
    bool failed_enable_value;
    uint32_t failed_enable_attempts_remaining;
    HostEvent events[HOST_EVENT_CAPACITY];
    uint32_t event_count;
} HostOutputDriver;

static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

static void HostRecordEvent(
    HostOutputDriver *driver,
    HostEventType type,
    uint8_t channel,
    bool value
)
{
    if (driver->event_count < HOST_EVENT_CAPACITY)
    {
        driver->events[driver->event_count].type = type;
        driver->events[driver->event_count].channel = channel;
        driver->events[driver->event_count].value = value;
        driver->event_count++;
    }
}

static bool HostWriteChannel(
    void *context,
    uint8_t channel,
    bool active
)
{
    HostOutputDriver *driver =
        (HostOutputDriver *)context;

    if ((driver == NULL) ||
        (channel >= DIGITAL_OUTPUT_BANK_MAX_CHANNELS))
    {
        return false;
    }

    HostRecordEvent(
        driver,
        HOST_EVENT_WRITE,
        channel,
        active
    );

    if ((channel == driver->failed_write_channel) &&
        (active == driver->failed_write_value) &&
        (driver->failed_write_attempts_remaining > 0U))
    {
        driver->failed_write_attempts_remaining--;
        return false;
    }

    driver->channel_level[channel] = active;
    return true;
}

static bool HostSetDriverEnabled(
    void *context,
    bool enabled
)
{
    HostOutputDriver *driver =
        (HostOutputDriver *)context;

    if (driver == NULL)
    {
        return false;
    }

    HostRecordEvent(
        driver,
        HOST_EVENT_ENABLE,
        0U,
        enabled
    );

    if ((enabled == driver->failed_enable_value) &&
        (driver->failed_enable_attempts_remaining > 0U))
    {
        driver->failed_enable_attempts_remaining--;
        return false;
    }

    driver->driver_enabled = enabled;
    return true;
}

static bool HostReadDriverFault(
    void *context,
    bool *fault_active
)
{
    HostOutputDriver *driver =
        (HostOutputDriver *)context;

    if ((driver == NULL) ||
        (fault_active == NULL))
    {
        return false;
    }

    HostRecordEvent(
        driver,
        HOST_EVENT_FAULT_READ,
        0U,
        driver->fault_active
    );

    if (!driver->fault_read_succeeds)
    {
        return false;
    }

    *fault_active = driver->fault_active;
    return true;
}

static void HostResetDriver(HostOutputDriver *driver)
{
    (void)memset(driver, 0, sizeof(*driver));
    driver->fault_read_succeeds = true;
    driver->failed_write_channel = HOST_INVALID_CHANNEL;
}

static void HostClearEvents(HostOutputDriver *driver)
{
    driver->event_count = 0U;
    (void)memset(driver->events, 0, sizeof(driver->events));
}

static DigitalOutputBankConfiguration HostConfiguration(
    HostOutputDriver *driver,
    uint8_t channel_count,
    bool with_enable,
    bool with_fault
)
{
    const DigitalOutputBankConfiguration configuration =
    {
        .channel_count = channel_count,
        .write_channel = HostWriteChannel,
        .set_driver_enabled =
            with_enable ? HostSetDriverEnabled : NULL,
        .read_driver_fault =
            with_fault ? HostReadDriverFault : NULL,
        .context = driver
    };

    return configuration;
}

static DigitalOutputBankSnapshot HostSnapshot(void)
{
    DigitalOutputBankSnapshot snapshot = {0};

    HOST_EXPECT(DigitalOutputBank_GetSnapshot(&snapshot));
    return snapshot;
}

static void HostExpectEvent(
    const HostOutputDriver *driver,
    uint32_t index,
    HostEventType type,
    uint8_t channel,
    bool value
)
{
    HOST_EXPECT(index < driver->event_count);

    if (index < driver->event_count)
    {
        HOST_EXPECT(driver->events[index].type == type);
        HOST_EXPECT(driver->events[index].channel == channel);
        HOST_EXPECT(driver->events[index].value == value);
    }
}

static void TestInvalidConfiguration(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;

    HostResetDriver(&driver);
    HOST_EXPECT(!DigitalOutputBank_Init(NULL));
    HOST_EXPECT(!DigitalOutputBank_IsReady());
    HOST_EXPECT(!DigitalOutputBank_Process(false));
    HOST_EXPECT(!DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));

    configuration = HostConfiguration(
        &driver,
        1U,
        false,
        false
    );
    configuration.write_channel = NULL;
    HOST_EXPECT(!DigitalOutputBank_Init(&configuration));

    configuration = HostConfiguration(
        &driver,
        0U,
        false,
        false
    );
    HOST_EXPECT(!DigitalOutputBank_Init(&configuration));

    configuration = HostConfiguration(
        &driver,
        3U,
        false,
        false
    );
    HOST_EXPECT(!DigitalOutputBank_Init(&configuration));
}

static void TestSafeInitializationOrder(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;

    HostResetDriver(&driver);
    driver.channel_level[0] = true;
    driver.channel_level[1] = true;
    driver.driver_enabled = true;
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        true
    );

    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    HOST_EXPECT(DigitalOutputBank_IsReady());
    HOST_EXPECT(driver.event_count == 3U);
    HostExpectEvent(
        &driver,
        0U,
        HOST_EVENT_ENABLE,
        0U,
        false
    );
    HostExpectEvent(
        &driver,
        1U,
        HOST_EVENT_WRITE,
        0U,
        false
    );
    HostExpectEvent(
        &driver,
        2U,
        HOST_EVENT_WRITE,
        1U,
        false
    );
    HOST_EXPECT(!driver.driver_enabled);
    HOST_EXPECT(!driver.channel_level[0]);
    HOST_EXPECT(!driver.channel_level[1]);

    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.configured);
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.channel_count == 2U);
    HOST_EXPECT(snapshot.driver_enable_supported);
    HOST_EXPECT(snapshot.fault_monitor_supported);
    HOST_EXPECT(!snapshot.fault_sample_valid);
    HOST_EXPECT(snapshot.safe_off_count == 1U);
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_INITIALIZATION
    );
}

static void TestInitializationFailures(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;

    HostResetDriver(&driver);
    driver.failed_enable_value = false;
    driver.failed_enable_attempts_remaining = 1U;
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HOST_EXPECT(!DigitalOutputBank_Init(&configuration));
    HOST_EXPECT(driver.event_count == 3U);
    HOST_EXPECT(!driver.channel_level[0]);
    HOST_EXPECT(!driver.channel_level[1]);
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.driver_enable_failure_count == 1U);

    HostResetDriver(&driver);
    driver.failed_write_channel = 0U;
    driver.failed_write_value = false;
    driver.failed_write_attempts_remaining = 1U;
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HOST_EXPECT(!DigitalOutputBank_Init(&configuration));
    HOST_EXPECT(driver.event_count == 3U);
    HostExpectEvent(
        &driver,
        2U,
        HOST_EVENT_WRITE,
        1U,
        false
    );
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.write_failure_count[0] == 1U);
}

static void TestRequestSeparationAndValidation(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    HostClearEvents(&driver);

    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    HOST_EXPECT(driver.event_count == 0U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.requested[0]);
    HOST_EXPECT(!snapshot.applied[0]);

    HOST_EXPECT(!DigitalOutputBank_SetRequested(2U, true));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.invalid_request_count == 1U);
    HOST_EXPECT(snapshot.requested[0]);
    HOST_EXPECT(!snapshot.requested[1]);
}

static void TestOrderedActivationAndIndependentUpdate(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    HOST_EXPECT(DigitalOutputBank_SetRequested(1U, true));
    HostClearEvents(&driver);

    HOST_EXPECT(DigitalOutputBank_Process(true));
    HOST_EXPECT(driver.event_count == 3U);
    HostExpectEvent(
        &driver,
        0U,
        HOST_EVENT_WRITE,
        0U,
        true
    );
    HostExpectEvent(
        &driver,
        1U,
        HOST_EVENT_WRITE,
        1U,
        true
    );
    HostExpectEvent(
        &driver,
        2U,
        HOST_EVENT_ENABLE,
        0U,
        true
    );
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.driver_enabled);
    HOST_EXPECT(snapshot.applied[0]);
    HOST_EXPECT(snapshot.applied[1]);
    HOST_EXPECT(snapshot.activation_count[0] == 1U);
    HOST_EXPECT(snapshot.activation_count[1] == 1U);

    HOST_EXPECT(DigitalOutputBank_SetRequested(1U, false));
    HostClearEvents(&driver);
    HOST_EXPECT(DigitalOutputBank_Process(true));
    HOST_EXPECT(driver.event_count == 1U);
    HostExpectEvent(
        &driver,
        0U,
        HOST_EVENT_WRITE,
        1U,
        false
    );
    HOST_EXPECT(driver.driver_enabled);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.applied[0]);
    HOST_EXPECT(!snapshot.applied[1]);
    HOST_EXPECT(snapshot.deactivation_count[1] == 1U);
}

static void HostActivateBoth(
    HostOutputDriver *driver,
    const DigitalOutputBankConfiguration *configuration
)
{
    HOST_EXPECT(DigitalOutputBank_Init(configuration));
    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    HOST_EXPECT(DigitalOutputBank_SetRequested(1U, true));
    HOST_EXPECT(DigitalOutputBank_Process(true));
    HOST_EXPECT(driver->driver_enabled);
}

static void TestPermissionAndExplicitSafeOff(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HostActivateBoth(&driver, &configuration);
    HostClearEvents(&driver);

    HOST_EXPECT(DigitalOutputBank_Process(false));
    HOST_EXPECT(driver.event_count == 3U);
    HostExpectEvent(
        &driver,
        0U,
        HOST_EVENT_ENABLE,
        0U,
        false
    );
    HOST_EXPECT(!driver.channel_level[0]);
    HOST_EXPECT(!driver.channel_level[1]);
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.requested[0]);
    HOST_EXPECT(!snapshot.requested[1]);
    HOST_EXPECT(!snapshot.applied[0]);
    HOST_EXPECT(!snapshot.applied[1]);
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_NOT_PERMITTED
    );

    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    HOST_EXPECT(DigitalOutputBank_Process(true));
    HostClearEvents(&driver);
    HOST_EXPECT(DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    HOST_EXPECT(driver.event_count == 3U);
    snapshot = HostSnapshot();
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT
    );
}

static void TestApplyFailuresRollback(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    HOST_EXPECT(DigitalOutputBank_SetRequested(1U, true));
    driver.failed_write_channel = 1U;
    driver.failed_write_value = true;
    driver.failed_write_attempts_remaining = 1U;
    HostClearEvents(&driver);

    HOST_EXPECT(!DigitalOutputBank_Process(true));
    HOST_EXPECT(!driver.driver_enabled);
    HOST_EXPECT(!driver.channel_level[0]);
    HOST_EXPECT(!driver.channel_level[1]);
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(!snapshot.requested[0]);
    HOST_EXPECT(!snapshot.requested[1]);
    HOST_EXPECT(!snapshot.applied[0]);
    HOST_EXPECT(!snapshot.applied[1]);
    HOST_EXPECT(snapshot.write_failure_count[1] == 1U);
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_CHANNEL_WRITE_FAILURE
    );

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    driver.failed_enable_value = true;
    driver.failed_enable_attempts_remaining = 1U;
    HOST_EXPECT(!DigitalOutputBank_Process(true));
    HOST_EXPECT(!driver.driver_enabled);
    HOST_EXPECT(!driver.channel_level[0]);
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.driver_enable_failure_count == 1U);
    HOST_EXPECT(
        snapshot.last_safe_off_reason ==
        DIGITAL_OUTPUT_SAFE_OFF_DRIVER_ENABLE_FAILURE
    );
}

static void TestFaultObservationAndRecovery(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;
    uint32_t safe_off_count;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        true
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    driver.fault_read_succeeds = false;
    HOST_EXPECT(!DigitalOutputBank_Process(true));
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.fault_sample_valid);
    HOST_EXPECT(snapshot.fault_read_failure_count == 1U);
    HOST_EXPECT(!snapshot.requested[0]);
    safe_off_count = snapshot.safe_off_count;
    HOST_EXPECT(!DigitalOutputBank_Process(false));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.safe_off_count == safe_off_count);
    HOST_EXPECT(snapshot.fault_read_failure_count == 2U);

    driver.fault_read_succeeds = true;
    driver.fault_active = true;
    HOST_EXPECT(!DigitalOutputBank_Process(false));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.fault_sample_valid);
    HOST_EXPECT(snapshot.driver_fault_active);
    HOST_EXPECT(snapshot.driver_fault_count == 1U);
    safe_off_count = snapshot.safe_off_count;
    HOST_EXPECT(!DigitalOutputBank_Process(false));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.safe_off_count == safe_off_count);
    HOST_EXPECT(snapshot.driver_fault_count == 1U);

    driver.fault_active = false;
    HOST_EXPECT(DigitalOutputBank_Process(false));
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.driver_fault_active);
    HOST_EXPECT(!snapshot.requested[0]);
    HOST_EXPECT(!snapshot.applied[0]);
}

static void TestNoRequestAndCurrentProfile(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    HostClearEvents(&driver);
    HOST_EXPECT(DigitalOutputBank_Process(true));
    HOST_EXPECT(driver.event_count == 0U);
    HOST_EXPECT(!driver.driver_enabled);

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        1U,
        false,
        false
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.driver_enable_supported);
    HOST_EXPECT(!snapshot.fault_monitor_supported);
    HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
    HOST_EXPECT(DigitalOutputBank_Process(true));
    HOST_EXPECT(driver.channel_level[0]);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.applied[0]);
    HOST_EXPECT(DigitalOutputBank_Process(false));
    HOST_EXPECT(!driver.channel_level[0]);
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.applied[0]);
}

static void TestSnapshotStringsAndIdempotence(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;
    uint32_t safe_off_count;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        2U,
        true,
        false
    );
    HostActivateBoth(&driver, &configuration);
    HOST_EXPECT(DigitalOutputBank_Process(false));
    snapshot = HostSnapshot();
    safe_off_count = snapshot.safe_off_count;
    HostClearEvents(&driver);
    HOST_EXPECT(DigitalOutputBank_Process(false));
    HOST_EXPECT(driver.event_count == 0U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.safe_off_count == safe_off_count);
    HOST_EXPECT(!DigitalOutputBank_GetSnapshot(NULL));

    HOST_EXPECT(strcmp(
        DigitalOutputBank_SafeOffReasonToString(
            DIGITAL_OUTPUT_SAFE_OFF_STOP_REQUEST),
        "STOP_REQUEST") == 0);
    HOST_EXPECT(strcmp(
        DigitalOutputBank_SafeOffReasonToString(
            DIGITAL_OUTPUT_SAFE_OFF_MAINTENANCE),
        "MAINTENANCE") == 0);
    HOST_EXPECT(strcmp(
        DigitalOutputBank_SafeOffReasonToString(
            (DigitalOutputSafeOffReason)99),
        "UNKNOWN") == 0);
}

static void TestCounterSaturation(void)
{
    HostOutputDriver driver;
    DigitalOutputBankConfiguration configuration;
    DigitalOutputBankSnapshot snapshot;
    uint32_t cycle;

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        1U,
        false,
        true
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        HOST_EXPECT(DigitalOutputBank_SetRequested(0U, true));
        HOST_EXPECT(DigitalOutputBank_Process(true));
        HOST_EXPECT(DigitalOutputBank_SetRequested(0U, false));
        HOST_EXPECT(DigitalOutputBank_Process(true));
        HOST_EXPECT(!DigitalOutputBank_SetRequested(1U, true));
        HOST_EXPECT(DigitalOutputBank_ForceSafeOff(
            DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    }

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        driver.fault_active = true;
        HOST_EXPECT(!DigitalOutputBank_Process(false));
        driver.fault_active = false;
        HOST_EXPECT(DigitalOutputBank_Process(false));
    }

    driver.fault_read_succeeds = false;
    HOST_EXPECT(!DigitalOutputBank_Process(false));
    HOST_EXPECT(!DigitalOutputBank_Process(false));
    HOST_EXPECT(!DigitalOutputBank_Process(false));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.activation_count[0] == 2U);
    HOST_EXPECT(snapshot.deactivation_count[0] == 2U);
    HOST_EXPECT(snapshot.invalid_request_count == 2U);
    HOST_EXPECT(snapshot.safe_off_count == 2U);
    HOST_EXPECT(snapshot.fault_read_failure_count == 2U);
    HOST_EXPECT(snapshot.driver_fault_count == 2U);

    driver.failed_write_channel = 0U;
    driver.failed_write_value = false;
    driver.failed_write_attempts_remaining = 4U;
    HOST_EXPECT(!DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    HOST_EXPECT(!DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    HOST_EXPECT(!DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.write_failure_count[0] == 2U);
    HOST_EXPECT(snapshot.driver_enable_failure_count == 0U);

    HostResetDriver(&driver);
    configuration = HostConfiguration(
        &driver,
        1U,
        true,
        false
    );
    HOST_EXPECT(DigitalOutputBank_Init(&configuration));
    driver.failed_enable_value = false;
    driver.failed_enable_attempts_remaining = 4U;
    HOST_EXPECT(!DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    HOST_EXPECT(!DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    HOST_EXPECT(!DigitalOutputBank_ForceSafeOff(
        DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.driver_enable_failure_count == 2U);
}

static void RunTest(
    const char *name,
    void (*test_function)(void)
)
{
    const uint32_t failures_before = host_failure_count;

    test_function();

    (void)printf(
        "%s: %s\n",
        name,
        host_failure_count == failures_before ? "PASS" : "FAIL"
    );
}

int main(void)
{
    RunTest("invalid_configuration", TestInvalidConfiguration);
    RunTest("safe_initialization", TestSafeInitializationOrder);
    RunTest("initialization_failures", TestInitializationFailures);
    RunTest(
        "request_separation_validation",
        TestRequestSeparationAndValidation
    );
    RunTest(
        "ordered_activation_independence",
        TestOrderedActivationAndIndependentUpdate
    );
    RunTest(
        "permission_explicit_safeoff",
        TestPermissionAndExplicitSafeOff
    );
    RunTest("apply_failure_rollback", TestApplyFailuresRollback);
    RunTest(
        "fault_observation_recovery",
        TestFaultObservationAndRecovery
    );
    RunTest("no_request_current_profile", TestNoRequestAndCurrentProfile);
    RunTest(
        "snapshot_strings_idempotence",
        TestSnapshotStringsAndIdempotence
    );
    RunTest("counter_saturation", TestCounterSaturation);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
