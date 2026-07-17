/**
 * @file digital_input_bank.h
 * @brief Provides bounded multi-channel digital input debouncing.
 */

#ifndef DIGITAL_INPUT_BANK_H
#define DIGITAL_INPUT_BANK_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Maximum number of digital inputs owned by the bank.
 */
#define DIGITAL_INPUT_BANK_MAX_CHANNELS       4U

/**
 * @brief Supported debounce interval range in milliseconds.
 */
#define DIGITAL_INPUT_BANK_MIN_DEBOUNCE_MS    1U
#define DIGITAL_INPUT_BANK_MAX_DEBOUNCE_MS    60000U

/**
 * @brief Logical input polarity applied to the physical level.
 */
typedef enum
{
    DIGITAL_INPUT_ACTIVE_HIGH = 0,
    DIGITAL_INPUT_ACTIVE_LOW
} DigitalInputPolarity;

/**
 * @brief Reads one physical channel level.
 *
 * @param context Optional application-owned callback context.
 * @param channel Zero-based configured channel index.
 * @param level_high Destination for the physical high/low level.
 * @return true when a valid sample was obtained; otherwise false.
 */
typedef bool (*DigitalInputReadCallback)(
    void *context,
    uint8_t channel,
    bool *level_high
);

/**
 * @brief Per-channel interpretation and timing policy.
 */
typedef struct
{
    DigitalInputPolarity polarity;
    uint32_t activation_debounce_ms;
    uint32_t deactivation_debounce_ms;
} DigitalInputChannelConfiguration;

/**
 * @brief Fixed input-bank configuration copied during initialization.
 */
typedef struct
{
    uint8_t channel_count;
    DigitalInputReadCallback read;
    void *read_context;
    DigitalInputChannelConfiguration
        channels[DIGITAL_INPUT_BANK_MAX_CHANNELS];
} DigitalInputBankConfiguration;

/**
 * @brief Read-only state and counters for one configured channel.
 */
typedef struct
{
    bool sample_valid;
    bool raw_level_high;
    bool raw_active;
    bool candidate_active;
    bool debounced_active;

    uint32_t activation_count;
    uint32_t deactivation_count;
    uint32_t read_failure_count;
    uint32_t recovery_count;
} DigitalInputChannelSnapshot;

/**
 * @brief Read-only snapshot of the complete digital input bank.
 */
typedef struct
{
    bool initialized;
    uint8_t channel_count;
    DigitalInputChannelSnapshot
        channels[DIGITAL_INPUT_BANK_MAX_CHANNELS];
} DigitalInputBankSnapshot;

/**
 * @brief Validates configuration and samples every configured channel.
 *
 * @param configuration Fixed bank policy and read callback.
 * @param current_tick_ms Current monotonic millisecond tick.
 * @return true when every initial sample succeeded; otherwise false.
 */
bool DigitalInputBank_Init(
    const DigitalInputBankConfiguration *configuration,
    uint32_t current_tick_ms
);

/**
 * @brief Samples and debounces every configured channel once.
 *
 * @param current_tick_ms Current monotonic millisecond tick.
 * @return true when the bank is initialized and every channel is valid after
 *         processing; otherwise false.
 */
bool DigitalInputBank_Process(uint32_t current_tick_ms);

/**
 * @brief Reports whether configuration and initial sampling succeeded.
 *
 * @return true when the bank is initialized; otherwise false.
 */
bool DigitalInputBank_IsReady(void);

/**
 * @brief Copies the complete bank snapshot.
 *
 * @param snapshot Destination for the bounded snapshot.
 * @return true when the destination is valid; otherwise false.
 */
bool DigitalInputBank_GetSnapshot(
    DigitalInputBankSnapshot *snapshot
);

/**
 * @brief Copies one configured channel snapshot.
 *
 * @param channel Zero-based configured channel index.
 * @param snapshot Destination for the channel snapshot.
 * @return true when the index and destination are valid; otherwise false.
 */
bool DigitalInputBank_GetChannelSnapshot(
    uint8_t channel,
    DigitalInputChannelSnapshot *snapshot
);

#endif /* DIGITAL_INPUT_BANK_H */
