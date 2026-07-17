/**
 * @file analog_monitor.h
 * @brief Provides non-blocking analog sampling, filtering, and range monitoring.
 */

#ifndef ANALOG_MONITOR_H
#define ANALOG_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Logical range classification of the monitored analog input.
 */
typedef enum
{
    ANALOG_RANGE_INITIALIZING = 0,
    ANALOG_RANGE_NORMAL,
    ANALOG_RANGE_UNDERVOLTAGE,
    ANALOG_RANGE_OVERVOLTAGE
} AnalogRangeStatus;

/**
 * @brief Read-only snapshot of the latest analog-monitoring results.
 */
typedef struct
{
    uint16_t latest_raw;
    uint16_t filtered_raw;
    uint32_t voltage_mv;
    AnalogRangeStatus range_status;
    bool measurement_valid;
} AnalogMonitorSnapshot;

/**
 * @brief Initializes the analog-monitoring module.
 *
 * MX_ADC1_Init() must already have completed before this function is called.
 * The module begins in ANALOG_RANGE_INITIALIZING until the moving-average
 * filter contains enough valid samples.
 */
void AnalogMonitor_Init(void);

/**
 * @brief Executes non-blocking analog-monitoring work.
 *
 * This function shall be called repeatedly from the main application loop.
 * It schedules ADC conversions, processes completed samples, updates the
 * moving-average filter, and evaluates persistent threshold violations.
 */
void AnalogMonitor_Process(void);

/**
 * @brief Supplies one completed ADC conversion to the monitoring module.
 *
 * This function is intended to be called from the ADC conversion-complete
 * callback. It shall only store the raw result and set a completion flag;
 * filtering, voltage conversion, and fault handling remain in the main loop.
 *
 * @param raw_value Completed 12-bit ADC conversion result.
 */
void AnalogMonitor_HandleConversionComplete(uint16_t raw_value);

/**
 * @brief Copies the latest monitoring results into a caller-owned structure.
 *
 * @param snapshot Destination for the current monitoring results.
 * @return true if the destination pointer was valid; otherwise false.
 */
bool AnalogMonitor_GetSnapshot(AnalogMonitorSnapshot *snapshot);

/**
 * @brief Checks whether the analog input is currently safe and normal.
 *
 * The input is considered normal only after the moving-average filter is
 * valid and the confirmed range status is ANALOG_RANGE_NORMAL.
 *
 * @return true if the measurement is valid and inside the normal range;
 *         otherwise false.
 */
bool AnalogMonitor_IsInputNormal(void);

/**
 * @brief Converts an analog range status into diagnostic text.
 *
 * @param status Analog range status.
 * @return Constant null-terminated status string.
 */
const char *AnalogMonitor_RangeStatusToString(
    AnalogRangeStatus status
);

#endif /* ANALOG_MONITOR_H */
