/**
 * @file analog_input_bank.h
 * @brief Provides bounded filtering and scaling for analog input channels.
 */

#ifndef ANALOG_INPUT_BANK_H
#define ANALOG_INPUT_BANK_H

#include <stdbool.h>
#include <stdint.h>

#define ANALOG_INPUT_BANK_MAX_CHANNELS       2U
#define ANALOG_INPUT_FILTER_WINDOW_SIZE      16U

/**
 * @brief Engineering unit associated with one analog channel.
 */
typedef enum
{
    ANALOG_INPUT_UNIT_MILLIVOLTS = 0,
    ANALOG_INPUT_UNIT_MICROAMPS
} AnalogInputUnit;

/**
 * @brief Public measurement and range state.
 */
typedef enum
{
    ANALOG_INPUT_STATE_INITIALIZING = 0,
    ANALOG_INPUT_STATE_NORMAL,
    ANALOG_INPUT_STATE_UNDER_RANGE,
    ANALOG_INPUT_STATE_OVER_RANGE,
    ANALOG_INPUT_STATE_STALE
} AnalogInputState;

/**
 * @brief Immutable scaling, range, and timing configuration for one channel.
 */
typedef struct
{
    AnalogInputUnit unit;
    uint16_t adc_max_raw;
    uint32_t gain_numerator;
    uint32_t gain_denominator;
    int32_t offset;
    int32_t normal_min;
    int32_t normal_max;
    uint32_t confirmation_ms;
    uint32_t stale_timeout_ms;
} AnalogInputChannelConfiguration;

/**
 * @brief Fixed complete bank configuration copied during initialization.
 */
typedef struct
{
    uint8_t channel_count;
    AnalogInputChannelConfiguration
        channels[ANALOG_INPUT_BANK_MAX_CHANNELS];
} AnalogInputBankConfiguration;

/**
 * @brief Read-only diagnostic snapshot for one channel.
 */
typedef struct
{
    bool configured;
    bool measurement_valid;
    bool ever_valid;
    bool sample_timestamp_valid;
    AnalogInputUnit unit;
    AnalogInputState state;
    uint16_t latest_raw;
    uint16_t filtered_raw;
    int32_t engineering_value;
    uint32_t last_sample_time_ms;
    uint32_t accepted_sample_count;
    uint32_t rejected_sample_count;
    uint32_t under_range_count;
    uint32_t over_range_count;
    uint32_t stale_count;
    uint32_t recovery_count;
} AnalogInputChannelSnapshot;

/**
 * @brief Read-only complete bank snapshot.
 */
typedef struct
{
    bool configured;
    bool ready;
    uint8_t channel_count;
    uint32_t invalid_request_count;
    AnalogInputChannelSnapshot
        channels[ANALOG_INPUT_BANK_MAX_CHANNELS];
} AnalogInputBankSnapshot;

/**
 * @brief Initializes every configured channel in the invalid startup state.
 *
 * @param configuration Fixed bank and channel configuration.
 * @param now_ms Current monotonic millisecond timestamp.
 * @return true when the complete configuration is valid; otherwise false.
 */
bool AnalogInputBank_Init(
    const AnalogInputBankConfiguration *configuration,
    uint32_t now_ms
);

/**
 * @brief Submits one raw sample from normal application context.
 *
 * @param channel Zero-based configured channel index.
 * @param raw_value Raw ADC sample.
 * @param now_ms Sample timestamp in milliseconds.
 * @return true when the sample was accepted; otherwise false.
 */
bool AnalogInputBank_SubmitSample(
    uint8_t channel,
    uint16_t raw_value,
    uint32_t now_ms
);

/**
 * @brief Performs bounded freshness processing for every configured channel.
 *
 * @param now_ms Current monotonic millisecond timestamp.
 */
void AnalogInputBank_Process(uint32_t now_ms);

/**
 * @brief Returns the configured channel count.
 *
 * @return Channel count, or zero when the bank is not ready.
 */
uint8_t AnalogInputBank_GetChannelCount(void);

/**
 * @brief Reports whether one channel is valid and inside its normal range.
 *
 * @param channel Zero-based configured channel index.
 * @return true when the channel is valid and normal; otherwise false.
 */
bool AnalogInputBank_IsChannelNormal(uint8_t channel);

/**
 * @brief Copies one channel snapshot.
 *
 * @param channel Zero-based configured channel index.
 * @param snapshot Destination for the copied state.
 * @return true when channel and destination are valid; otherwise false.
 */
bool AnalogInputBank_GetChannelSnapshot(
    uint8_t channel,
    AnalogInputChannelSnapshot *snapshot
);

/**
 * @brief Copies the complete bank snapshot.
 *
 * @param snapshot Destination for the copied state.
 * @return true when the destination is valid; otherwise false.
 */
bool AnalogInputBank_GetSnapshot(
    AnalogInputBankSnapshot *snapshot
);

/**
 * @brief Converts a unit to stable English diagnostic text.
 */
const char *AnalogInputBank_UnitToString(AnalogInputUnit unit);

/**
 * @brief Converts a channel state to stable English diagnostic text.
 */
const char *AnalogInputBank_StateToString(AnalogInputState state);

#endif /* ANALOG_INPUT_BANK_H */
