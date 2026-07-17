/**
 * @file analog_input_bank_host_test.c
 * @brief Host unit tests for the deterministic analog input bank.
 */

#include "analog_input_bank.h"

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t host_assertion_count;
static uint32_t host_failure_count;

static void HostExpect(bool condition, const char *expression, int line)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf("FAIL line %d: %s\n", line, expression);
    }
}

#define HOST_EXPECT(expression) \
    HostExpect((expression), #expression, __LINE__)

static AnalogInputBankConfiguration HostConfiguration(uint8_t count)
{
    AnalogInputBankConfiguration configuration = {0};

    configuration.channel_count = count;
    configuration.channels[0].unit = ANALOG_INPUT_UNIT_MILLIVOLTS;
    configuration.channels[0].adc_max_raw = 1000U;
    configuration.channels[0].gain_numerator = 1U;
    configuration.channels[0].gain_denominator = 1U;
    configuration.channels[0].normal_min = 100;
    configuration.channels[0].normal_max = 900;
    configuration.channels[0].confirmation_ms = 10U;
    configuration.channels[0].stale_timeout_ms = 50U;

    configuration.channels[1].unit = ANALOG_INPUT_UNIT_MICROAMPS;
    configuration.channels[1].adc_max_raw = 1000U;
    configuration.channels[1].gain_numerator = 2U;
    configuration.channels[1].gain_denominator = 1U;
    configuration.channels[1].offset = 10;
    configuration.channels[1].normal_min = 200;
    configuration.channels[1].normal_max = 1800;
    configuration.channels[1].confirmation_ms = 20U;
    configuration.channels[1].stale_timeout_ms = 80U;

    return configuration;
}

static void HostFill(
    uint8_t channel,
    uint16_t raw,
    uint32_t *now_ms
)
{
    uint8_t index;

    for (index = 0U;
         index < ANALOG_INPUT_FILTER_WINDOW_SIZE;
         index++)
    {
        HOST_EXPECT(AnalogInputBank_SubmitSample(
            channel,
            raw,
            *now_ms
        ));
        (*now_ms)++;
    }
}

static AnalogInputChannelSnapshot HostChannel(uint8_t channel)
{
    AnalogInputChannelSnapshot snapshot = {0};

    HOST_EXPECT(AnalogInputBank_GetChannelSnapshot(channel, &snapshot));
    return snapshot;
}

static void TestInvalidConfiguration(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(1U);

    HOST_EXPECT(!AnalogInputBank_Init(NULL, 0U));
    configuration.channel_count = 0U;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(3U);
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(1U);
    configuration.channels[0].unit = (AnalogInputUnit)99;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(1U);
    configuration.channels[0].adc_max_raw = 0U;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(1U);
    configuration.channels[0].gain_numerator = 0U;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(1U);
    configuration.channels[0].gain_denominator = 0U;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(1U);
    configuration.channels[0].normal_min = 900;
    configuration.channels[0].normal_max = 900;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(1U);
    configuration.channels[0].normal_min = 901;
    configuration.channels[0].normal_max = 900;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(1U);
    configuration.channels[0].confirmation_ms = 0U;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    configuration = HostConfiguration(1U);
    configuration.channels[0].stale_timeout_ms = 0U;
    HOST_EXPECT(!AnalogInputBank_Init(&configuration, 0U));
    HOST_EXPECT(AnalogInputBank_GetChannelCount() == 0U);
}

static void TestInitializationAndValidation(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(2U);
    AnalogInputBankSnapshot bank;
    AnalogInputChannelSnapshot channel;

    HOST_EXPECT(AnalogInputBank_Init(&configuration, 5U));
    HOST_EXPECT(AnalogInputBank_GetChannelCount() == 2U);
    channel = HostChannel(0U);
    HOST_EXPECT(channel.configured);
    HOST_EXPECT(!channel.measurement_valid);
    HOST_EXPECT(!channel.ever_valid);
    HOST_EXPECT(channel.state == ANALOG_INPUT_STATE_INITIALIZING);
    HOST_EXPECT(!channel.sample_timestamp_valid);
    HOST_EXPECT(!AnalogInputBank_IsChannelNormal(0U));
    HOST_EXPECT(!AnalogInputBank_GetChannelSnapshot(2U, &channel));
    HOST_EXPECT(!AnalogInputBank_GetChannelSnapshot(0U, NULL));
    HOST_EXPECT(!AnalogInputBank_GetSnapshot(NULL));

    HOST_EXPECT(!AnalogInputBank_SubmitSample(2U, 10U, 6U));
    HOST_EXPECT(!AnalogInputBank_SubmitSample(0U, 1001U, 6U));
    HOST_EXPECT(AnalogInputBank_GetSnapshot(&bank));
    HOST_EXPECT(bank.invalid_request_count == 2U);
    HOST_EXPECT(bank.channels[0].rejected_sample_count == 1U);
    HOST_EXPECT(!bank.channels[0].sample_timestamp_valid);
}

static void TestFilteringScalingAndBoundaries(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(2U);
    AnalogInputChannelSnapshot snapshot;
    uint32_t now_ms = 0U;
    uint8_t index;

    HOST_EXPECT(AnalogInputBank_Init(&configuration, now_ms));

    for (index = 0U; index < 15U; index++)
    {
        HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 500U, now_ms++));
    }

    snapshot = HostChannel(0U);
    HOST_EXPECT(!snapshot.measurement_valid);
    HOST_EXPECT(snapshot.latest_raw == 500U);
    HOST_EXPECT(snapshot.filtered_raw == 500U);
    HOST_EXPECT(snapshot.engineering_value == 500);

    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 516U, now_ms++));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.measurement_valid);
    HOST_EXPECT(snapshot.ever_valid);
    HOST_EXPECT(snapshot.filtered_raw == 501U);
    HOST_EXPECT(snapshot.engineering_value == 501);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    now_ms = 100U;
    HostFill(1U, 95U, &now_ms);
    snapshot = HostChannel(1U);
    HOST_EXPECT(snapshot.filtered_raw == 95U);
    HOST_EXPECT(snapshot.engineering_value == 200);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    now_ms = 200U;
    HostFill(1U, 895U, &now_ms);
    snapshot = HostChannel(1U);
    HOST_EXPECT(snapshot.engineering_value == 1800);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);
}

static void TestEngineeringSaturation(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(1U);
    AnalogInputChannelSnapshot snapshot;
    uint32_t now_ms = 0U;

    configuration.channels[0].adc_max_raw = UINT16_MAX;
    configuration.channels[0].gain_numerator = UINT32_MAX;
    configuration.channels[0].normal_min = INT32_MIN;
    configuration.channels[0].normal_max = INT32_MAX;
    HOST_EXPECT(AnalogInputBank_Init(&configuration, now_ms));
    HostFill(0U, UINT16_MAX, &now_ms);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.engineering_value == INT32_MAX);

    configuration = HostConfiguration(1U);
    configuration.channels[0].offset = INT32_MIN;
    configuration.channels[0].normal_min = INT32_MIN;
    configuration.channels[0].normal_max = INT32_MAX;
    HOST_EXPECT(AnalogInputBank_Init(&configuration, 0U));
    now_ms = 0U;
    HostFill(0U, 0U, &now_ms);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.engineering_value == INT32_MIN);
}

static void TestRangeConfirmationAndRecovery(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(1U);
    AnalogInputChannelSnapshot snapshot;
    uint32_t now_ms = 0U;

    configuration.channels[0].normal_min = 30;
    configuration.channels[0].confirmation_ms = 11U;
    HOST_EXPECT(AnalogInputBank_Init(&configuration, now_ms));
    HostFill(0U, 500U, &now_ms);
    HostFill(0U, 0U, &now_ms);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    now_ms += 9U;
    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 0U, now_ms));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    now_ms++;
    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 0U, now_ms));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_UNDER_RANGE);
    HOST_EXPECT(snapshot.under_range_count == 1U);

    HostFill(0U, 500U, &now_ms);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    HostFill(0U, 1000U, &now_ms);
    now_ms += 20U;
    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 1000U, now_ms));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_OVER_RANGE);
    HOST_EXPECT(snapshot.over_range_count == 1U);
}

static void TestRangeCandidateChangeRestartsConfirmation(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(1U);
    AnalogInputChannelSnapshot snapshot;
    uint32_t now_ms = 0U;
    uint8_t index;

    configuration.channels[0].normal_min = 480;
    configuration.channels[0].normal_max = 520;
    configuration.channels[0].confirmation_ms = 10U;
    HOST_EXPECT(AnalogInputBank_Init(&configuration, now_ms));

    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 0U, now_ms++));

    for (index = 1U;
         index < ANALOG_INPUT_FILTER_WINDOW_SIZE;
         index++)
    {
        HOST_EXPECT(AnalogInputBank_SubmitSample(
            0U,
            500U,
            now_ms++
        ));
    }

    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.filtered_raw == 468U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 1000U, now_ms++));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.filtered_raw == 531U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    now_ms += 8U;
    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 1000U, now_ms++));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_NORMAL);

    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 1000U, now_ms));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_OVER_RANGE);
    HOST_EXPECT(snapshot.under_range_count == 0U);
    HOST_EXPECT(snapshot.over_range_count == 1U);
}

static void TestIndependentChannels(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(2U);
    AnalogInputChannelSnapshot channel0;
    AnalogInputChannelSnapshot channel1;
    uint32_t now_ms = 0U;
    uint8_t index;

    HOST_EXPECT(AnalogInputBank_Init(&configuration, now_ms));

    for (index = 0U;
         index < ANALOG_INPUT_FILTER_WINDOW_SIZE;
         index++)
    {
        HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 400U, now_ms));
        HOST_EXPECT(AnalogInputBank_SubmitSample(1U, 300U, now_ms));
        now_ms++;
    }

    channel0 = HostChannel(0U);
    channel1 = HostChannel(1U);
    HOST_EXPECT(channel0.engineering_value == 400);
    HOST_EXPECT(channel1.engineering_value == 610);
    HOST_EXPECT(channel0.unit == ANALOG_INPUT_UNIT_MILLIVOLTS);
    HOST_EXPECT(channel1.unit == ANALOG_INPUT_UNIT_MICROAMPS);
    HOST_EXPECT(channel0.accepted_sample_count == 2U);
    HOST_EXPECT(channel1.accepted_sample_count == 2U);
}

static void TestStaleAndRecovery(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(1U);
    AnalogInputChannelSnapshot snapshot;
    uint32_t now_ms = 0U;

    HOST_EXPECT(AnalogInputBank_Init(&configuration, now_ms));
    AnalogInputBank_Process(49U);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_INITIALIZING);
    AnalogInputBank_Process(50U);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_STALE);
    HOST_EXPECT(snapshot.stale_count == 1U);
    HOST_EXPECT(!snapshot.ever_valid);
    AnalogInputBank_Process(100U);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.stale_count == 1U);

    now_ms = 101U;
    HostFill(0U, 500U, &now_ms);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.measurement_valid);
    HOST_EXPECT(snapshot.recovery_count == 0U);

    AnalogInputBank_Process(now_ms + 48U);
    HOST_EXPECT(AnalogInputBank_IsChannelNormal(0U));
    AnalogInputBank_Process(now_ms + 49U);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_STALE);
    HOST_EXPECT(snapshot.ever_valid);
    HOST_EXPECT(!snapshot.measurement_valid);

    now_ms += 51U;
    HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 500U, now_ms++));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_INITIALIZING);
    HOST_EXPECT(!snapshot.measurement_valid);
    HostFill(0U, 500U, &now_ms);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.measurement_valid);
    HOST_EXPECT(snapshot.recovery_count == 1U);
}

static void TestTickWraparound(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(1U);
    AnalogInputChannelSnapshot snapshot;

    HOST_EXPECT(AnalogInputBank_Init(
        &configuration,
        UINT32_MAX - 20U
    ));
    AnalogInputBank_Process(28U);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_INITIALIZING);
    AnalogInputBank_Process(29U);
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.state == ANALOG_INPUT_STATE_STALE);
}

static void TestCounterSaturationAndStrings(void)
{
    AnalogInputBankConfiguration configuration = HostConfiguration(1U);
    AnalogInputBankSnapshot bank;
    AnalogInputChannelSnapshot snapshot;
    uint32_t now_ms = 0U;
    uint8_t cycle;

    HOST_EXPECT(AnalogInputBank_Init(&configuration, now_ms));

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        HOST_EXPECT(!AnalogInputBank_SubmitSample(2U, 0U, now_ms));
        HOST_EXPECT(!AnalogInputBank_SubmitSample(0U, 1001U, now_ms));
    }

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        HOST_EXPECT(AnalogInputBank_SubmitSample(0U, 500U, now_ms++));
    }

    HOST_EXPECT(AnalogInputBank_GetSnapshot(&bank));
    snapshot = bank.channels[0];
    HOST_EXPECT(bank.invalid_request_count == 2U);
    HOST_EXPECT(snapshot.rejected_sample_count == 2U);
    HOST_EXPECT(snapshot.accepted_sample_count == 2U);

    configuration = HostConfiguration(1U);
    configuration.channels[0].confirmation_ms = 1U;
    configuration.channels[0].stale_timeout_ms = 50U;
    HOST_EXPECT(AnalogInputBank_Init(&configuration, 0U));
    now_ms = 0U;
    HostFill(0U, 500U, &now_ms);

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        HostFill(0U, 0U, &now_ms);
        HostFill(0U, 500U, &now_ms);
    }

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        HostFill(0U, 1000U, &now_ms);
        HostFill(0U, 500U, &now_ms);
    }

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        snapshot = HostChannel(0U);
        AnalogInputBank_Process(
            snapshot.last_sample_time_ms + 50U
        );
        now_ms = snapshot.last_sample_time_ms + 51U;
        HostFill(0U, 500U, &now_ms);
    }

    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.under_range_count == 2U);
    HOST_EXPECT(snapshot.over_range_count == 2U);
    HOST_EXPECT(snapshot.stale_count == 2U);
    HOST_EXPECT(snapshot.recovery_count == 2U);

    HOST_EXPECT(strcmp(
        AnalogInputBank_UnitToString(ANALOG_INPUT_UNIT_MILLIVOLTS),
        "mV") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_UnitToString(ANALOG_INPUT_UNIT_MICROAMPS),
        "uA") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_UnitToString((AnalogInputUnit)99),
        "UNKNOWN") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_StateToString(
            ANALOG_INPUT_STATE_INITIALIZING),
        "INITIALIZING") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_StateToString(ANALOG_INPUT_STATE_NORMAL),
        "NORMAL") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_StateToString(
            ANALOG_INPUT_STATE_UNDER_RANGE),
        "UNDER_RANGE") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_StateToString(
            ANALOG_INPUT_STATE_OVER_RANGE),
        "OVER_RANGE") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_StateToString(ANALOG_INPUT_STATE_STALE),
        "STALE") == 0);
    HOST_EXPECT(strcmp(
        AnalogInputBank_StateToString((AnalogInputState)99),
        "UNKNOWN") == 0);
}

static void RunTest(const char *name, void (*test_function)(void))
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
    RunTest("initialization_validation", TestInitializationAndValidation);
    RunTest("filtering_scaling_boundaries", TestFilteringScalingAndBoundaries);
    RunTest("engineering_saturation", TestEngineeringSaturation);
    RunTest("range_confirmation_recovery", TestRangeConfirmationAndRecovery);
    RunTest(
        "range_candidate_change",
        TestRangeCandidateChangeRestartsConfirmation
    );
    RunTest("independent_channels", TestIndependentChannels);
    RunTest("stale_recovery", TestStaleAndRecovery);
    RunTest("tick_wraparound", TestTickWraparound);
    RunTest("counter_saturation_strings", TestCounterSaturationAndStrings);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
