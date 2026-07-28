/**
 * @file digital_input_bank_host_test.c
 * @brief Host-unit coverage for the four-channel digital input bank.
 */

#include "digital_input_bank.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct
{
    bool levels_high[DIGITAL_INPUT_BANK_MAX_CHANNELS];
    bool read_failures[DIGITAL_INPUT_BANK_MAX_CHANNELS];
    uint32_t read_calls[DIGITAL_INPUT_BANK_MAX_CHANNELS];
} HostInputSource;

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

static bool HostReadInput(
    void *context,
    uint8_t channel,
    bool *level_high
)
{
    HostInputSource *source = (HostInputSource *)context;

    if ((source == NULL) ||
        (level_high == NULL) ||
        (channel >= DIGITAL_INPUT_BANK_MAX_CHANNELS))
    {
        return false;
    }

    source->read_calls[channel]++;

    if (source->read_failures[channel])
    {
        return false;
    }

    *level_high = source->levels_high[channel];
    return true;
}

static DigitalInputBankConfiguration HostConfiguration(
    HostInputSource *source,
    uint8_t channel_count,
    uint32_t activation_ms,
    uint32_t deactivation_ms
)
{
    DigitalInputBankConfiguration configuration = {0};
    uint8_t channel;

    configuration.channel_count = channel_count;
    configuration.read = HostReadInput;
    configuration.read_context = source;

    for (channel = 0U;
         channel < DIGITAL_INPUT_BANK_MAX_CHANNELS;
         channel++)
    {
        configuration.channels[channel].polarity =
            DIGITAL_INPUT_ACTIVE_HIGH;
        configuration.channels[channel].activation_debounce_ms =
            activation_ms;
        configuration.channels[channel].deactivation_debounce_ms =
            deactivation_ms;
    }

    return configuration;
}

static void HostResetSource(HostInputSource *source)
{
    memset(source, 0, sizeof(*source));
}

static DigitalInputChannelSnapshot HostChannel(uint8_t channel)
{
    DigitalInputChannelSnapshot snapshot = {0};

    HOST_EXPECT(
        DigitalInputBank_GetChannelSnapshot(
            channel,
            &snapshot
        )
    );
    return snapshot;
}

static void TestInvalidConfiguration(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;

    HostResetSource(&source);
    HOST_EXPECT(!DigitalInputBank_Init(NULL, 0U));
    HOST_EXPECT(!DigitalInputBank_IsReady());
    HOST_EXPECT(!DigitalInputBank_Process(0U));

    configuration = HostConfiguration(&source, 1U, 30U, 30U);
    configuration.read = NULL;
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(&source, 0U, 30U, 30U);
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(&source, 5U, 30U, 30U);
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(&source, 1U, 30U, 30U);
    configuration.channels[0].polarity =
        (DigitalInputPolarity)99;
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(&source, 1U, 0U, 30U);
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(&source, 1U, 30U, 0U);
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(
        &source,
        1U,
        DIGITAL_INPUT_BANK_MAX_DEBOUNCE_MS + 1U,
        30U
    );
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));

    configuration = HostConfiguration(
        &source,
        1U,
        30U,
        DIGITAL_INPUT_BANK_MAX_DEBOUNCE_MS + 1U
    );
    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));
}

static void TestInitialSampling(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputBankSnapshot snapshot;
    uint8_t channel;

    HostResetSource(&source);
    configuration = HostConfiguration(&source, 4U, 30U, 30U);

    HOST_EXPECT(DigitalInputBank_Init(&configuration, 100U));
    HOST_EXPECT(DigitalInputBank_IsReady());
    HOST_EXPECT(DigitalInputBank_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(snapshot.channel_count == 4U);

    for (channel = 0U; channel < 4U; channel++)
    {
        HOST_EXPECT(source.read_calls[channel] == 1U);
        HOST_EXPECT(snapshot.channels[channel].sample_valid);
        HOST_EXPECT(!snapshot.channels[channel].raw_level_high);
        HOST_EXPECT(!snapshot.channels[channel].raw_active);
        HOST_EXPECT(!snapshot.channels[channel].debounced_active);
    }

    HOST_EXPECT(!DigitalInputBank_GetSnapshot(NULL));
    HOST_EXPECT(!DigitalInputBank_GetChannelSnapshot(4U, NULL));
}

static void TestInitialReadFailure(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputBankSnapshot snapshot;

    HostResetSource(&source);
    source.read_failures[2] = true;
    configuration = HostConfiguration(&source, 4U, 30U, 30U);

    HOST_EXPECT(!DigitalInputBank_Init(&configuration, 0U));
    HOST_EXPECT(!DigitalInputBank_IsReady());
    HOST_EXPECT(DigitalInputBank_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.initialized);
    HOST_EXPECT(snapshot.channel_count == 4U);
    HOST_EXPECT(snapshot.channels[2].read_failure_count == 1U);
    HOST_EXPECT(source.read_calls[3] == 0U);
}

static void TestPolarityAndBoundary(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputChannelSnapshot snapshot;

    HostResetSource(&source);
    source.levels_high[1] = true;
    configuration = HostConfiguration(&source, 2U, 30U, 30U);
    configuration.channels[1].polarity = DIGITAL_INPUT_ACTIVE_LOW;
    HOST_EXPECT(DigitalInputBank_Init(&configuration, 100U));

    source.levels_high[0] = true;
    source.levels_high[1] = false;
    HOST_EXPECT(DigitalInputBank_Process(110U));

    HOST_EXPECT(DigitalInputBank_Process(139U));
    snapshot = HostChannel(0U);
    HOST_EXPECT(!snapshot.debounced_active);
    snapshot = HostChannel(1U);
    HOST_EXPECT(!snapshot.debounced_active);

    HOST_EXPECT(DigitalInputBank_Process(140U));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.raw_level_high);
    HOST_EXPECT(snapshot.raw_active);
    HOST_EXPECT(snapshot.debounced_active);
    HOST_EXPECT(snapshot.activation_count == 1U);
    snapshot = HostChannel(1U);
    HOST_EXPECT(!snapshot.raw_level_high);
    HOST_EXPECT(snapshot.raw_active);
    HOST_EXPECT(snapshot.debounced_active);
    HOST_EXPECT(snapshot.activation_count == 1U);
}

static void TestBounce(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputChannelSnapshot snapshot;

    HostResetSource(&source);
    configuration = HostConfiguration(&source, 1U, 30U, 30U);
    HOST_EXPECT(DigitalInputBank_Init(&configuration, 0U));

    source.levels_high[0] = true;
    HOST_EXPECT(DigitalInputBank_Process(10U));
    source.levels_high[0] = false;
    HOST_EXPECT(DigitalInputBank_Process(20U));
    source.levels_high[0] = true;
    HOST_EXPECT(DigitalInputBank_Process(30U));

    HOST_EXPECT(DigitalInputBank_Process(59U));
    snapshot = HostChannel(0U);
    HOST_EXPECT(!snapshot.debounced_active);
    HOST_EXPECT(snapshot.activation_count == 0U);

    HOST_EXPECT(DigitalInputBank_Process(60U));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.debounced_active);
    HOST_EXPECT(snapshot.activation_count == 1U);
}

static void TestAsymmetricDebounce(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputChannelSnapshot snapshot;

    HostResetSource(&source);
    configuration = HostConfiguration(&source, 1U, 10U, 40U);
    HOST_EXPECT(DigitalInputBank_Init(&configuration, 0U));

    source.levels_high[0] = true;
    HOST_EXPECT(DigitalInputBank_Process(5U));
    HOST_EXPECT(DigitalInputBank_Process(15U));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.debounced_active);

    source.levels_high[0] = false;
    HOST_EXPECT(DigitalInputBank_Process(20U));
    HOST_EXPECT(DigitalInputBank_Process(59U));
    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.debounced_active);

    HOST_EXPECT(DigitalInputBank_Process(60U));
    snapshot = HostChannel(0U);
    HOST_EXPECT(!snapshot.debounced_active);
    HOST_EXPECT(snapshot.activation_count == 1U);
    HOST_EXPECT(snapshot.deactivation_count == 1U);
}

static void TestIndependentChannels(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputChannelSnapshot snapshot;
    uint8_t channel;

    HostResetSource(&source);
    configuration = HostConfiguration(&source, 4U, 10U, 10U);
    configuration.channels[1].activation_debounce_ms = 20U;
    configuration.channels[2].activation_debounce_ms = 30U;
    configuration.channels[3].activation_debounce_ms = 40U;
    HOST_EXPECT(DigitalInputBank_Init(&configuration, 0U));

    source.levels_high[2] = true;
    HOST_EXPECT(DigitalInputBank_Process(5U));
    HOST_EXPECT(DigitalInputBank_Process(34U));
    snapshot = HostChannel(2U);
    HOST_EXPECT(!snapshot.debounced_active);
    HOST_EXPECT(DigitalInputBank_Process(35U));
    snapshot = HostChannel(2U);
    HOST_EXPECT(snapshot.debounced_active);

    for (channel = 0U; channel < 4U; channel++)
    {
        snapshot = HostChannel(channel);
        HOST_EXPECT(
            snapshot.debounced_active ==
            (channel == 2U)
        );
    }

    source.levels_high[0] = true;
    source.levels_high[1] = true;
    source.levels_high[3] = true;
    HOST_EXPECT(DigitalInputBank_Process(100U));
    HOST_EXPECT(DigitalInputBank_Process(110U));
    HOST_EXPECT(HostChannel(0U).debounced_active);
    HOST_EXPECT(!HostChannel(1U).debounced_active);
    HOST_EXPECT(!HostChannel(3U).debounced_active);
    HOST_EXPECT(DigitalInputBank_Process(120U));
    HOST_EXPECT(HostChannel(1U).debounced_active);
    HOST_EXPECT(DigitalInputBank_Process(130U));
    HOST_EXPECT(!HostChannel(3U).debounced_active);
    HOST_EXPECT(DigitalInputBank_Process(140U));
    HOST_EXPECT(HostChannel(3U).debounced_active);
}

static void TestReadFailureRecovery(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputChannelSnapshot snapshot;

    HostResetSource(&source);
    configuration = HostConfiguration(&source, 2U, 30U, 40U);
    HOST_EXPECT(DigitalInputBank_Init(&configuration, 0U));

    source.read_failures[1] = true;
    HOST_EXPECT(!DigitalInputBank_Process(10U));
    snapshot = HostChannel(1U);
    HOST_EXPECT(!snapshot.sample_valid);
    HOST_EXPECT(snapshot.read_failure_count == 1U);
    HOST_EXPECT(HostChannel(0U).sample_valid);

    source.read_failures[1] = false;
    source.levels_high[1] = true;
    HOST_EXPECT(!DigitalInputBank_Process(20U));
    HOST_EXPECT(!DigitalInputBank_Process(49U));
    snapshot = HostChannel(1U);
    HOST_EXPECT(!snapshot.sample_valid);

    HOST_EXPECT(DigitalInputBank_Process(50U));
    snapshot = HostChannel(1U);
    HOST_EXPECT(snapshot.sample_valid);
    HOST_EXPECT(snapshot.debounced_active);
    HOST_EXPECT(snapshot.recovery_count == 1U);
    HOST_EXPECT(snapshot.activation_count == 1U);

    source.read_failures[1] = true;
    HOST_EXPECT(!DigitalInputBank_Process(60U));
    source.read_failures[1] = false;
    source.levels_high[1] = false;
    HOST_EXPECT(!DigitalInputBank_Process(70U));
    source.levels_high[1] = true;
    HOST_EXPECT(!DigitalInputBank_Process(80U));
    source.read_failures[1] = true;
    HOST_EXPECT(!DigitalInputBank_Process(90U));
    source.read_failures[1] = false;
    source.levels_high[1] = false;
    HOST_EXPECT(!DigitalInputBank_Process(100U));
    HOST_EXPECT(!DigitalInputBank_Process(139U));
    HOST_EXPECT(DigitalInputBank_Process(140U));
    snapshot = HostChannel(1U);
    HOST_EXPECT(snapshot.sample_valid);
    HOST_EXPECT(!snapshot.debounced_active);
    HOST_EXPECT(snapshot.recovery_count == 2U);
    HOST_EXPECT(snapshot.deactivation_count == 1U);
}

static void TestTickWraparound(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;

    HostResetSource(&source);
    configuration = HostConfiguration(&source, 1U, 30U, 30U);
    HOST_EXPECT(DigitalInputBank_Init(&configuration, 0U));

    source.levels_high[0] = true;
    HOST_EXPECT(
        DigitalInputBank_Process(UINT32_MAX - 10U)
    );
    HOST_EXPECT(DigitalInputBank_Process(18U));
    HOST_EXPECT(!HostChannel(0U).debounced_active);
    HOST_EXPECT(DigitalInputBank_Process(19U));
    HOST_EXPECT(HostChannel(0U).debounced_active);
}

static void TestCounterSaturation(void)
{
    HostInputSource source;
    DigitalInputBankConfiguration configuration;
    DigitalInputChannelSnapshot snapshot;
    uint32_t cycle;
    uint32_t tick_ms = 0U;

    HostResetSource(&source);
    configuration = HostConfiguration(&source, 1U, 1U, 1U);
    HOST_EXPECT(DigitalInputBank_Init(&configuration, tick_ms));

    for (cycle = 0U; cycle < 4U; cycle++)
    {
        source.levels_high[0] = true;
        HOST_EXPECT(DigitalInputBank_Process(++tick_ms));
        HOST_EXPECT(DigitalInputBank_Process(++tick_ms));
        source.levels_high[0] = false;
        HOST_EXPECT(DigitalInputBank_Process(++tick_ms));
        HOST_EXPECT(DigitalInputBank_Process(++tick_ms));
    }

    source.read_failures[0] = true;
    HOST_EXPECT(!DigitalInputBank_Process(++tick_ms));
    HOST_EXPECT(!DigitalInputBank_Process(++tick_ms));
    HOST_EXPECT(!DigitalInputBank_Process(++tick_ms));

    snapshot = HostChannel(0U);
    HOST_EXPECT(snapshot.activation_count == 2U);
    HOST_EXPECT(snapshot.deactivation_count == 2U);
    HOST_EXPECT(snapshot.read_failure_count == 2U);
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
    RunTest("initial_sampling", TestInitialSampling);
    RunTest("initial_read_failure", TestInitialReadFailure);
    RunTest("polarity_boundary", TestPolarityAndBoundary);
    RunTest("bounce", TestBounce);
    RunTest("asymmetric_debounce", TestAsymmetricDebounce);
    RunTest("independent_channels", TestIndependentChannels);
    RunTest("read_failure_recovery", TestReadFailureRecovery);
    RunTest("tick_wraparound", TestTickWraparound);
    RunTest("counter_saturation", TestCounterSaturation);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
