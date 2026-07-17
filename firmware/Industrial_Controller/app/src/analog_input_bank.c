/**
 * @file analog_input_bank.c
 * @brief Implements deterministic multi-channel analog input processing.
 */

#include "analog_input_bank.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef ANALOG_INPUT_BANK_TEST_COUNTER_MAX
#define ANALOG_INPUT_BANK_COUNTER_MAX \
    ANALOG_INPUT_BANK_TEST_COUNTER_MAX
#else
#define ANALOG_INPUT_BANK_COUNTER_MAX UINT32_MAX
#endif

typedef struct
{
    uint16_t samples[ANALOG_INPUT_FILTER_WINDOW_SIZE];
    uint32_t sample_sum;
    uint32_t freshness_reference_ms;
    uint32_t candidate_start_ms;
    uint8_t sample_count;
    uint8_t next_sample_index;
    AnalogInputState candidate_state;
    bool candidate_active;
    bool recovering_after_valid;
} AnalogInputChannelRuntime;

static AnalogInputBankConfiguration bank_configuration;
static AnalogInputBankSnapshot bank_snapshot;
static AnalogInputChannelRuntime
    channel_runtime[ANALOG_INPUT_BANK_MAX_CHANNELS];

_Static_assert(
    ANALOG_INPUT_BANK_MAX_CHANNELS <= UINT8_MAX,
    "Analog channel count must fit in uint8_t"
);

_Static_assert(
    (ANALOG_INPUT_FILTER_WINDOW_SIZE > 0U) &&
    (ANALOG_INPUT_FILTER_WINDOW_SIZE <= UINT8_MAX),
    "Analog filter window must fit in uint8_t"
);

_Static_assert(
    ANALOG_INPUT_FILTER_WINDOW_SIZE <=
        (UINT32_MAX / UINT16_MAX),
    "Analog filter sum must fit in uint32_t"
);

static void AnalogInputBank_IncrementCounter(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < ANALOG_INPUT_BANK_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static bool AnalogInputBank_IsUnitValid(AnalogInputUnit unit)
{
    return
        (unit == ANALOG_INPUT_UNIT_MILLIVOLTS) ||
        (unit == ANALOG_INPUT_UNIT_MICROAMPS);
}

static bool AnalogInputBank_IsChannelConfigurationValid(
    const AnalogInputChannelConfiguration *configuration
)
{
    return
        (configuration != NULL) &&
        AnalogInputBank_IsUnitValid(configuration->unit) &&
        (configuration->adc_max_raw > 0U) &&
        (configuration->gain_numerator > 0U) &&
        (configuration->gain_denominator > 0U) &&
        (configuration->normal_min < configuration->normal_max) &&
        (configuration->confirmation_ms > 0U) &&
        (configuration->stale_timeout_ms > 0U);
}

static bool AnalogInputBank_IsConfigurationValid(
    const AnalogInputBankConfiguration *configuration
)
{
    uint8_t channel;

    if ((configuration == NULL) ||
        (configuration->channel_count == 0U) ||
        (configuration->channel_count >
         ANALOG_INPUT_BANK_MAX_CHANNELS))
    {
        return false;
    }

    for (channel = 0U;
         channel < configuration->channel_count;
         channel++)
    {
        if (!AnalogInputBank_IsChannelConfigurationValid(
                &configuration->channels[channel]))
        {
            return false;
        }
    }

    return true;
}

static int32_t AnalogInputBank_ConvertEngineeringValue(
    uint8_t channel,
    uint16_t filtered_raw
)
{
    const AnalogInputChannelConfiguration *configuration =
        &bank_configuration.channels[channel];
    const uint64_t scaled =
        (((uint64_t)filtered_raw *
          (uint64_t)configuration->gain_numerator) +
         ((uint64_t)configuration->gain_denominator / 2ULL)) /
        (uint64_t)configuration->gain_denominator;
    int64_t result;

    if (scaled > (uint64_t)INT64_MAX)
    {
        return INT32_MAX;
    }

    result =
        (int64_t)scaled +
        (int64_t)configuration->offset;

    if (result > (int64_t)INT32_MAX)
    {
        return INT32_MAX;
    }

    if (result < (int64_t)INT32_MIN)
    {
        return INT32_MIN;
    }

    return (int32_t)result;
}

static AnalogInputState AnalogInputBank_Classify(
    uint8_t channel,
    int32_t engineering_value
)
{
    const AnalogInputChannelConfiguration *configuration =
        &bank_configuration.channels[channel];

    if (engineering_value < configuration->normal_min)
    {
        return ANALOG_INPUT_STATE_UNDER_RANGE;
    }

    if (engineering_value > configuration->normal_max)
    {
        return ANALOG_INPUT_STATE_OVER_RANGE;
    }

    return ANALOG_INPUT_STATE_NORMAL;
}

static void AnalogInputBank_ResetFilter(uint8_t channel)
{
    AnalogInputChannelRuntime *runtime =
        &channel_runtime[channel];

    (void)memset(runtime->samples, 0, sizeof(runtime->samples));
    runtime->sample_sum = 0U;
    runtime->sample_count = 0U;
    runtime->next_sample_index = 0U;
    runtime->candidate_state = ANALOG_INPUT_STATE_NORMAL;
    runtime->candidate_start_ms = 0U;
    runtime->candidate_active = false;
}

static void AnalogInputBank_UpdateRange(
    uint8_t channel,
    uint32_t now_ms
)
{
    AnalogInputChannelSnapshot *snapshot =
        &bank_snapshot.channels[channel];
    AnalogInputChannelRuntime *runtime =
        &channel_runtime[channel];
    const AnalogInputState detected_state =
        AnalogInputBank_Classify(
            channel,
            snapshot->engineering_value
        );

    if ((snapshot->state == ANALOG_INPUT_STATE_INITIALIZING) ||
        (snapshot->state == ANALOG_INPUT_STATE_STALE))
    {
        snapshot->state = ANALOG_INPUT_STATE_NORMAL;
    }

    if (detected_state == ANALOG_INPUT_STATE_NORMAL)
    {
        snapshot->state = ANALOG_INPUT_STATE_NORMAL;
        runtime->candidate_state = ANALOG_INPUT_STATE_NORMAL;
        runtime->candidate_start_ms = 0U;
        runtime->candidate_active = false;
        return;
    }

    if (detected_state == snapshot->state)
    {
        runtime->candidate_active = false;
        return;
    }

    if (!runtime->candidate_active ||
        (runtime->candidate_state != detected_state))
    {
        runtime->candidate_state = detected_state;
        runtime->candidate_start_ms = now_ms;
        runtime->candidate_active = true;
        return;
    }

    if ((uint32_t)(now_ms - runtime->candidate_start_ms) <
        bank_configuration.channels[channel].confirmation_ms)
    {
        return;
    }

    snapshot->state = detected_state;
    runtime->candidate_active = false;

    if (detected_state == ANALOG_INPUT_STATE_UNDER_RANGE)
    {
        AnalogInputBank_IncrementCounter(
            &snapshot->under_range_count
        );
    }
    else
    {
        AnalogInputBank_IncrementCounter(
            &snapshot->over_range_count
        );
    }
}

bool AnalogInputBank_Init(
    const AnalogInputBankConfiguration *configuration,
    uint32_t now_ms
)
{
    uint8_t channel;

    (void)memset(&bank_configuration, 0, sizeof(bank_configuration));
    (void)memset(&bank_snapshot, 0, sizeof(bank_snapshot));
    (void)memset(channel_runtime, 0, sizeof(channel_runtime));

    if (!AnalogInputBank_IsConfigurationValid(configuration))
    {
        return false;
    }

    bank_configuration = *configuration;
    bank_snapshot.configured = true;
    bank_snapshot.ready = true;
    bank_snapshot.channel_count = configuration->channel_count;

    for (channel = 0U;
         channel < configuration->channel_count;
         channel++)
    {
        bank_snapshot.channels[channel].configured = true;
        bank_snapshot.channels[channel].unit =
            configuration->channels[channel].unit;
        bank_snapshot.channels[channel].state =
            ANALOG_INPUT_STATE_INITIALIZING;
        channel_runtime[channel].freshness_reference_ms = now_ms;
        channel_runtime[channel].candidate_state =
            ANALOG_INPUT_STATE_NORMAL;
    }

    return true;
}

bool AnalogInputBank_SubmitSample(
    uint8_t channel,
    uint16_t raw_value,
    uint32_t now_ms
)
{
    AnalogInputChannelRuntime *runtime;
    AnalogInputChannelSnapshot *snapshot;

    if (!bank_snapshot.ready ||
        (channel >= bank_snapshot.channel_count))
    {
        AnalogInputBank_IncrementCounter(
            &bank_snapshot.invalid_request_count
        );
        return false;
    }

    snapshot = &bank_snapshot.channels[channel];

    if (raw_value >
        bank_configuration.channels[channel].adc_max_raw)
    {
        AnalogInputBank_IncrementCounter(
            &snapshot->rejected_sample_count
        );
        AnalogInputBank_IncrementCounter(
            &bank_snapshot.invalid_request_count
        );
        return false;
    }

    runtime = &channel_runtime[channel];

    if (snapshot->state == ANALOG_INPUT_STATE_STALE)
    {
        snapshot->state = ANALOG_INPUT_STATE_INITIALIZING;
        snapshot->measurement_valid = false;
    }

    snapshot->latest_raw = raw_value;
    snapshot->last_sample_time_ms = now_ms;
    snapshot->sample_timestamp_valid = true;
    runtime->freshness_reference_ms = now_ms;

    if (runtime->sample_count < ANALOG_INPUT_FILTER_WINDOW_SIZE)
    {
        runtime->samples[runtime->next_sample_index] = raw_value;
        runtime->sample_sum += raw_value;
        runtime->sample_count++;
    }
    else
    {
        runtime->sample_sum -=
            runtime->samples[runtime->next_sample_index];
        runtime->samples[runtime->next_sample_index] = raw_value;
        runtime->sample_sum += raw_value;
    }

    runtime->next_sample_index++;

    if (runtime->next_sample_index >=
        ANALOG_INPUT_FILTER_WINDOW_SIZE)
    {
        runtime->next_sample_index = 0U;
    }

    snapshot->filtered_raw =
        (uint16_t)(runtime->sample_sum / runtime->sample_count);
    snapshot->engineering_value =
        AnalogInputBank_ConvertEngineeringValue(
            channel,
            snapshot->filtered_raw
        );
    AnalogInputBank_IncrementCounter(
        &snapshot->accepted_sample_count
    );

    if (runtime->sample_count < ANALOG_INPUT_FILTER_WINDOW_SIZE)
    {
        snapshot->measurement_valid = false;
        snapshot->state = ANALOG_INPUT_STATE_INITIALIZING;
        runtime->candidate_active = false;
        return true;
    }

    snapshot->measurement_valid = true;

    if (!snapshot->ever_valid)
    {
        snapshot->ever_valid = true;
    }
    else if (runtime->recovering_after_valid)
    {
        AnalogInputBank_IncrementCounter(
            &snapshot->recovery_count
        );
        runtime->recovering_after_valid = false;
    }

    AnalogInputBank_UpdateRange(channel, now_ms);
    return true;
}

void AnalogInputBank_Process(uint32_t now_ms)
{
    uint8_t channel;

    if (!bank_snapshot.ready)
    {
        return;
    }

    for (channel = 0U;
         channel < bank_snapshot.channel_count;
         channel++)
    {
        AnalogInputChannelSnapshot *snapshot =
            &bank_snapshot.channels[channel];
        AnalogInputChannelRuntime *runtime =
            &channel_runtime[channel];

        if (snapshot->state == ANALOG_INPUT_STATE_STALE)
        {
            continue;
        }

        if ((uint32_t)(
                now_ms - runtime->freshness_reference_ms
            ) < bank_configuration.channels[channel].stale_timeout_ms)
        {
            continue;
        }

        runtime->recovering_after_valid = snapshot->ever_valid;
        snapshot->measurement_valid = false;
        snapshot->state = ANALOG_INPUT_STATE_STALE;
        AnalogInputBank_IncrementCounter(&snapshot->stale_count);
        AnalogInputBank_ResetFilter(channel);
    }
}

uint8_t AnalogInputBank_GetChannelCount(void)
{
    return bank_snapshot.ready ? bank_snapshot.channel_count : 0U;
}

bool AnalogInputBank_IsChannelNormal(uint8_t channel)
{
    return
        bank_snapshot.ready &&
        (channel < bank_snapshot.channel_count) &&
        bank_snapshot.channels[channel].measurement_valid &&
        (bank_snapshot.channels[channel].state ==
         ANALOG_INPUT_STATE_NORMAL);
}

bool AnalogInputBank_GetChannelSnapshot(
    uint8_t channel,
    AnalogInputChannelSnapshot *snapshot
)
{
    if ((snapshot == NULL) ||
        !bank_snapshot.configured ||
        (channel >= bank_snapshot.channel_count))
    {
        return false;
    }

    *snapshot = bank_snapshot.channels[channel];
    return true;
}

bool AnalogInputBank_GetSnapshot(AnalogInputBankSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = bank_snapshot;
    return true;
}

const char *AnalogInputBank_UnitToString(AnalogInputUnit unit)
{
    switch (unit)
    {
        case ANALOG_INPUT_UNIT_MILLIVOLTS:
            return "mV";

        case ANALOG_INPUT_UNIT_MICROAMPS:
            return "uA";

        default:
            return "UNKNOWN";
    }
}

const char *AnalogInputBank_StateToString(AnalogInputState state)
{
    switch (state)
    {
        case ANALOG_INPUT_STATE_INITIALIZING:
            return "INITIALIZING";

        case ANALOG_INPUT_STATE_NORMAL:
            return "NORMAL";

        case ANALOG_INPUT_STATE_UNDER_RANGE:
            return "UNDER_RANGE";

        case ANALOG_INPUT_STATE_OVER_RANGE:
            return "OVER_RANGE";

        case ANALOG_INPUT_STATE_STALE:
            return "STALE";

        default:
            return "UNKNOWN";
    }
}
