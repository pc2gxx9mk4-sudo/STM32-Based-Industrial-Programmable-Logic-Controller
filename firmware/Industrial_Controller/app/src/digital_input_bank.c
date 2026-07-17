/**
 * @file digital_input_bank.c
 * @brief Implements bounded, pin-independent digital input debouncing.
 */

#include "digital_input_bank.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef DIGITAL_INPUT_BANK_TEST_COUNTER_MAX
#define DIGITAL_INPUT_BANK_COUNTER_MAX \
    DIGITAL_INPUT_BANK_TEST_COUNTER_MAX
#else
#define DIGITAL_INPUT_BANK_COUNTER_MAX UINT32_MAX
#endif

/**
 * @brief Private runtime state for one configured channel.
 */
typedef struct
{
    bool sample_valid;
    bool raw_level_high;
    bool raw_active;
    bool candidate_active;
    bool debounced_active;
    bool recovery_tracking;

    uint32_t candidate_since_ms;
    uint32_t activation_count;
    uint32_t deactivation_count;
    uint32_t read_failure_count;
    uint32_t recovery_count;
} DigitalInputChannelState;

static bool digital_input_bank_ready = false;
static DigitalInputBankConfiguration digital_input_configuration;
static DigitalInputChannelState
    digital_input_states[DIGITAL_INPUT_BANK_MAX_CHANNELS];

_Static_assert(
    DIGITAL_INPUT_BANK_MAX_CHANNELS <= UINT8_MAX,
    "Digital input channel count must fit in uint8_t"
);

/**
 * @brief Increments a historical counter without wrapping.
 */
static void DigitalInputBank_IncrementCounter(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter < DIGITAL_INPUT_BANK_COUNTER_MAX))
    {
        (*counter)++;
    }
}

/**
 * @brief Validates one debounce interval.
 */
static bool DigitalInputBank_IsIntervalValid(
    uint32_t interval_ms
)
{
    return
        (interval_ms >=
         DIGITAL_INPUT_BANK_MIN_DEBOUNCE_MS) &&
        (interval_ms <=
         DIGITAL_INPUT_BANK_MAX_DEBOUNCE_MS);
}

/**
 * @brief Validates the complete fixed bank configuration.
 */
static bool DigitalInputBank_IsConfigurationValid(
    const DigitalInputBankConfiguration *configuration
)
{
    uint8_t channel;

    if ((configuration == NULL) ||
        (configuration->read == NULL) ||
        (configuration->channel_count == 0U) ||
        (configuration->channel_count >
         DIGITAL_INPUT_BANK_MAX_CHANNELS))
    {
        return false;
    }

    for (channel = 0U;
         channel < configuration->channel_count;
         channel++)
    {
        const DigitalInputChannelConfiguration *channel_configuration =
            &configuration->channels[channel];

        if ((channel_configuration->polarity !=
             DIGITAL_INPUT_ACTIVE_HIGH) &&
            (channel_configuration->polarity !=
             DIGITAL_INPUT_ACTIVE_LOW))
        {
            return false;
        }

        if (!DigitalInputBank_IsIntervalValid(
                channel_configuration
                    ->activation_debounce_ms) ||
            !DigitalInputBank_IsIntervalValid(
                channel_configuration
                    ->deactivation_debounce_ms))
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief Applies configured polarity to one physical level.
 */
static bool DigitalInputBank_InterpretActive(
    uint8_t channel,
    bool level_high
)
{
    if (digital_input_configuration
            .channels[channel].polarity ==
        DIGITAL_INPUT_ACTIVE_LOW)
    {
        return !level_high;
    }

    return level_high;
}

/**
 * @brief Returns the interval applicable to one candidate state.
 */
static uint32_t DigitalInputBank_GetCandidateInterval(
    uint8_t channel,
    bool candidate_active
)
{
    if (candidate_active)
    {
        return digital_input_configuration
            .channels[channel]
            .activation_debounce_ms;
    }

    return digital_input_configuration
        .channels[channel]
        .deactivation_debounce_ms;
}

/**
 * @brief Publishes one matured candidate and its transition counter.
 */
static void DigitalInputBank_ConfirmCandidate(
    DigitalInputChannelState *state
)
{
    if (state->debounced_active !=
        state->candidate_active)
    {
        state->debounced_active =
            state->candidate_active;

        if (state->debounced_active)
        {
            DigitalInputBank_IncrementCounter(
                &state->activation_count
            );
        }
        else
        {
            DigitalInputBank_IncrementCounter(
                &state->deactivation_count
            );
        }
    }
}

/**
 * @brief Copies private state into a public channel snapshot.
 */
static void DigitalInputBank_CopyChannelSnapshot(
    const DigitalInputChannelState *state,
    DigitalInputChannelSnapshot *snapshot
)
{
    snapshot->sample_valid = state->sample_valid;
    snapshot->raw_level_high = state->raw_level_high;
    snapshot->raw_active = state->raw_active;
    snapshot->candidate_active = state->candidate_active;
    snapshot->debounced_active = state->debounced_active;
    snapshot->activation_count = state->activation_count;
    snapshot->deactivation_count = state->deactivation_count;
    snapshot->read_failure_count = state->read_failure_count;
    snapshot->recovery_count = state->recovery_count;
}

bool DigitalInputBank_Init(
    const DigitalInputBankConfiguration *configuration,
    uint32_t current_tick_ms
)
{
    uint8_t channel;

    digital_input_bank_ready = false;

    memset(
        &digital_input_configuration,
        0,
        sizeof(digital_input_configuration)
    );
    memset(
        digital_input_states,
        0,
        sizeof(digital_input_states)
    );

    if (!DigitalInputBank_IsConfigurationValid(
            configuration))
    {
        return false;
    }

    digital_input_configuration = *configuration;

    for (channel = 0U;
         channel < digital_input_configuration.channel_count;
         channel++)
    {
        DigitalInputChannelState *state =
            &digital_input_states[channel];
        bool level_high = false;

        if (!digital_input_configuration.read(
                digital_input_configuration.read_context,
                channel,
                &level_high))
        {
            DigitalInputBank_IncrementCounter(
                &state->read_failure_count
            );
            return false;
        }

        state->sample_valid = true;
        state->raw_level_high = level_high;
        state->raw_active =
            DigitalInputBank_InterpretActive(
                channel,
                level_high
            );
        state->candidate_active = state->raw_active;
        state->debounced_active = false;
        state->candidate_since_ms = current_tick_ms;
    }

    digital_input_bank_ready = true;
    return true;
}

bool DigitalInputBank_Process(uint32_t current_tick_ms)
{
    uint8_t channel;
    bool all_channels_valid = true;

    if (!digital_input_bank_ready)
    {
        return false;
    }

    for (channel = 0U;
         channel < digital_input_configuration.channel_count;
         channel++)
    {
        DigitalInputChannelState *state =
            &digital_input_states[channel];
        bool level_high = false;
        bool raw_active;
        uint32_t interval_ms;

        if (!digital_input_configuration.read(
                digital_input_configuration.read_context,
                channel,
                &level_high))
        {
            state->sample_valid = false;
            state->recovery_tracking = false;
            DigitalInputBank_IncrementCounter(
                &state->read_failure_count
            );
            all_channels_valid = false;
            continue;
        }

        raw_active = DigitalInputBank_InterpretActive(
            channel,
            level_high
        );
        state->raw_level_high = level_high;
        state->raw_active = raw_active;

        if (!state->sample_valid)
        {
            if (!state->recovery_tracking ||
                (raw_active != state->candidate_active))
            {
                state->candidate_active = raw_active;
                state->candidate_since_ms = current_tick_ms;
                state->recovery_tracking = true;
                all_channels_valid = false;
                continue;
            }

            interval_ms =
                DigitalInputBank_GetCandidateInterval(
                    channel,
                    state->candidate_active
                );

            if ((uint32_t)(current_tick_ms -
                           state->candidate_since_ms) <
                interval_ms)
            {
                all_channels_valid = false;
                continue;
            }

            DigitalInputBank_ConfirmCandidate(state);
            state->sample_valid = true;
            state->recovery_tracking = false;
            DigitalInputBank_IncrementCounter(
                &state->recovery_count
            );
            continue;
        }

        if (raw_active != state->candidate_active)
        {
            state->candidate_active = raw_active;
            state->candidate_since_ms = current_tick_ms;
            continue;
        }

        if (state->candidate_active ==
            state->debounced_active)
        {
            continue;
        }

        interval_ms = DigitalInputBank_GetCandidateInterval(
            channel,
            state->candidate_active
        );

        if ((uint32_t)(current_tick_ms -
                       state->candidate_since_ms) >=
            interval_ms)
        {
            DigitalInputBank_ConfirmCandidate(state);
        }
    }

    return all_channels_valid;
}

bool DigitalInputBank_IsReady(void)
{
    return digital_input_bank_ready;
}

bool DigitalInputBank_GetSnapshot(
    DigitalInputBankSnapshot *snapshot
)
{
    uint8_t channel;

    if (snapshot == NULL)
    {
        return false;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->initialized = digital_input_bank_ready;
    snapshot->channel_count =
        digital_input_configuration.channel_count;

    for (channel = 0U;
         channel < snapshot->channel_count;
         channel++)
    {
        DigitalInputBank_CopyChannelSnapshot(
            &digital_input_states[channel],
            &snapshot->channels[channel]
        );
    }

    return true;
}

bool DigitalInputBank_GetChannelSnapshot(
    uint8_t channel,
    DigitalInputChannelSnapshot *snapshot
)
{
    if ((snapshot == NULL) ||
        (channel >=
         digital_input_configuration.channel_count))
    {
        return false;
    }

    DigitalInputBank_CopyChannelSnapshot(
        &digital_input_states[channel],
        snapshot
    );
    return true;
}
