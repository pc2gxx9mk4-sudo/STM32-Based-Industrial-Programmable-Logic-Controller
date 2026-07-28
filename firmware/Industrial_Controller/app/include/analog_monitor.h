/**
 * @file analog_monitor.h
 * @brief Adapts profile-selected ADC1 acquisition to the analog input bank.
 */

#ifndef ANALOG_MONITOR_H
#define ANALOG_MONITOR_H

#include "analog_input_bank.h"

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Channel-zero compatibility range classification.
 */
typedef enum
{
    ANALOG_RANGE_INITIALIZING = 0,
    ANALOG_RANGE_NORMAL,
    ANALOG_RANGE_UNDERVOLTAGE,
    ANALOG_RANGE_OVERVOLTAGE,
    ANALOG_RANGE_STALE
} AnalogRangeStatus;

/**
 * @brief Channel-zero compatibility and acquisition diagnostic snapshot.
 */
typedef struct
{
    uint16_t latest_raw;
    uint16_t filtered_raw;
    uint32_t voltage_mv;
    AnalogRangeStatus range_status;
    bool measurement_valid;
    bool ready;
    bool ever_valid;
    uint32_t accepted_sample_count;
    uint32_t rejected_sample_count;
    uint32_t stale_count;
    uint32_t recovery_count;
    uint32_t conversion_start_failure_count;
    uint32_t adc_error_count;
    uint32_t sample_overrun_count;
} AnalogMonitorSnapshot;

/**
 * @brief Initializes the current PA0/ADC1_IN0 adapter and input bank.
 *
 * MX_ADC1_Init() must already have completed.
 *
 * @return true when the current profile initialized; otherwise false.
 */
bool AnalogMonitor_Init(void);

/** @brief Initializes the current adapter with validated startup calibration. */
bool AnalogMonitor_InitWithConfiguration(
    const AnalogInputChannelConfiguration *configuration
);

/** @brief Initializes the adapter with the complete selected-profile policy. */
bool AnalogMonitor_InitWithBankConfiguration(
    const AnalogInputBankConfiguration *configuration
);

/** @brief Copies the reviewed current-profile default channel policy. */
bool AnalogMonitor_GetDefaultConfiguration(
    AnalogInputChannelConfiguration *configuration
);

/** @brief Copies the reviewed selected-profile analog policy. */
bool AnalogMonitor_GetDefaultBankConfiguration(
    AnalogInputBankConfiguration *configuration
);

/**
 * @brief Executes non-blocking acquisition, bank, and fault work.
 */
void AnalogMonitor_Process(void);

/**
 * @brief Publishes one completed ADC1 conversion from interrupt context.
 *
 * @param raw_value Completed 12-bit ADC result.
 */
void AnalogMonitor_HandleConversionComplete(uint16_t raw_value);

/**
 * @brief Publishes one complete selected-profile ADC sequence from an ISR.
 *
 * @param raw_values Ordered rank samples.
 * @param sample_count Number of samples; must equal the active profile count.
 */
void AnalogMonitor_HandleSequenceComplete(
    const uint16_t *raw_values,
    uint8_t sample_count
);

/**
 * @brief Copies the channel-zero compatibility snapshot.
 *
 * @param snapshot Destination for the current results.
 * @return true when initialized and destination is valid; otherwise false.
 */
bool AnalogMonitor_GetSnapshot(AnalogMonitorSnapshot *snapshot);

/**
 * @brief Copies the complete analog input bank snapshot.
 */
bool AnalogMonitor_GetBankSnapshot(AnalogInputBankSnapshot *snapshot);

/**
 * @brief Reports whether the current adapter is initialized and ready.
 */
bool AnalogMonitor_IsReady(void);

/**
 * @brief Checks whether channel zero is valid and normal.
 */
bool AnalogMonitor_IsInputNormal(void);

/**
 * @brief Converts a compatibility status into diagnostic text.
 */
const char *AnalogMonitor_RangeStatusToString(AnalogRangeStatus status);

#endif /* ANALOG_MONITOR_H */
