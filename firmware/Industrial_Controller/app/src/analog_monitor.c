/**
 * @file analog_monitor.c
 * @brief Implements non-blocking ADC sampling, filtering, and range monitoring.
 */

#include "analog_monitor.h"

#include "adc.h"
#include "fault_manager.h"
#include "stm32f4xx_hal.h"

#include <stddef.h>
#include <string.h>

/**
 * @brief Interval between ADC conversion requests.
 */
#define ANALOG_SAMPLE_PERIOD_MS          10U

/**
 * @brief Number of samples retained by the moving-average filter.
 */
#define ANALOG_FILTER_WINDOW_SIZE        16U

/**
 * @brief Maximum result produced by a 12-bit ADC.
 */
#define ANALOG_ADC_MAX_RAW               4095U

/**
 * @brief Nominal ADC reference voltage used for prototype conversion.
 */
#define ANALOG_ADC_REFERENCE_MV          3300U

/**
 * @brief Lowest voltage considered inside the valid operating range.
 */
#define ANALOG_VALID_MIN_MV              500U

/**
 * @brief Highest voltage considered inside the valid operating range.
 */
#define ANALOG_VALID_MAX_MV              2800U

/**
 * @brief Time an abnormal condition must persist before it is accepted.
 */
#define ANALOG_RANGE_CONFIRMATION_MS     100U

_Static_assert(
    ANALOG_FILTER_WINDOW_SIZE > 0U,
    "Analog filter window must contain at least one sample"
);

_Static_assert(
    ANALOG_VALID_MIN_MV < ANALOG_VALID_MAX_MV,
    "Analog minimum threshold must be below maximum threshold"
);

/**
 * @brief Circular buffer containing the latest ADC samples.
 */
static uint16_t sample_buffer[ANALOG_FILTER_WINDOW_SIZE];

/**
 * @brief Sum of all valid samples currently stored in the filter.
 *
 * A running sum avoids traversing the complete filter window every time
 * a new conversion result is processed.
 */
static uint32_t sample_sum = 0U;

/**
 * @brief Number of valid samples currently stored in the filter.
 */
static uint8_t sample_count = 0U;

/**
 * @brief Buffer position that will receive the next ADC sample.
 */
static uint8_t next_sample_index = 0U;

/**
 * @brief Tick value recorded when the latest conversion was requested.
 */
static uint32_t last_conversion_request_ms = 0U;

/**
 * @brief Abnormal range currently awaiting persistence confirmation.
 */
static AnalogRangeStatus pending_range_status =
    ANALOG_RANGE_NORMAL;

/**
 * @brief Tick value when the pending abnormal range was first detected.
 */
static uint32_t pending_range_start_ms = 0U;

/**
 * @brief Indicates whether an abnormal range is awaiting confirmation.
 */
static bool pending_range_active = false;

/**
 * @brief Indicates that an interrupt-driven ADC conversion is active.
 *
 * This variable is shared between normal application context and the ADC
 * interrupt callback.
 */
static volatile bool conversion_in_progress = false;

/**
 * @brief Indicates that one completed sample is awaiting processing.
 *
 * The ADC interrupt callback sets this flag. The main loop clears it after
 * copying the completed sample.
 */
static volatile bool completed_sample_available = false;

/**
 * @brief Raw ADC value supplied by the conversion-complete callback.
 */
static volatile uint16_t completed_sample_raw = 0U;

/**
 * @brief Latest public monitoring results.
 *
 * This structure is updated only from normal application context, not from
 * the ADC interrupt callback.
 */
static AnalogMonitorSnapshot current_snapshot;

/**
 * @brief Converts a filtered ADC count into millivolts.
 *
 * @param raw_value Filtered 12-bit ADC result.
 * @return Approximate input voltage in millivolts.
 */
static uint32_t AnalogMonitor_RawToMillivolts(
    uint16_t raw_value
)
{
    /*
     * Adding half the divisor provides integer rounding instead of always
     * truncating the calculated voltage downward.
     */
    return (
        ((uint32_t)raw_value *
         ANALOG_ADC_REFERENCE_MV) +
        (ANALOG_ADC_MAX_RAW / 2U)
    ) / ANALOG_ADC_MAX_RAW;
}

/**
 * @brief Classifies one filtered voltage measurement.
 *
 * The exact boundary values, 500 mV and 2800 mV, are considered normal.
 *
 * @param voltage_mv Filtered ADC input voltage in millivolts.
 * @return Range classification corresponding to the voltage.
 */
static AnalogRangeStatus AnalogMonitor_ClassifyVoltage(
    uint32_t voltage_mv
)
{
    if (voltage_mv < ANALOG_VALID_MIN_MV)
    {
        return ANALOG_RANGE_UNDERVOLTAGE;
    }

    if (voltage_mv > ANALOG_VALID_MAX_MV)
    {
        return ANALOG_RANGE_OVERVOLTAGE;
    }

    return ANALOG_RANGE_NORMAL;
}

/**
 * @brief Activates the fault corresponding to a confirmed analog range.
 *
 * This function runs in normal application context, not inside the ADC
 * interrupt callback.
 */
static void AnalogMonitor_ActivateConfirmedFault(void)
{
    FaultId requested_fault = FAULT_NONE;

    switch (current_snapshot.range_status)
    {
        case ANALOG_RANGE_UNDERVOLTAGE:
            requested_fault =
                FAULT_ANALOG_UNDERVOLTAGE;
            break;

        case ANALOG_RANGE_OVERVOLTAGE:
            requested_fault =
                FAULT_ANALOG_OVERVOLTAGE;
            break;

        case ANALOG_RANGE_INITIALIZING:
        case ANALOG_RANGE_NORMAL:
        default:
            return;
    }

    /*
     * FaultManager owns the latched fault. Avoid repeatedly requesting
     * activation while any fault is already active.
     */
    if (!FaultManager_IsActive())
    {
        (void)FaultManager_Activate(
            requested_fault
        );
    }
}

/**
 * @brief Updates the public range status using persistence confirmation.
 *
 * Abnormal conditions must remain continuously present for 100 ms before
 * they are accepted. A return to the normal range is accepted immediately.
 *
 * @param current_time_ms Current HAL system tick.
 */
static void AnalogMonitor_UpdateRangeStatus(
    uint32_t current_time_ms
)
{
    const AnalogRangeStatus detected_status =
        AnalogMonitor_ClassifyVoltage(
            current_snapshot.voltage_mv
        );

    /*
     * Once the filter first becomes valid, NORMAL is used as the initial
     * confirmed condition. An abnormal startup voltage must still satisfy
     * the normal 100 ms persistence requirement.
     */
    if (current_snapshot.range_status ==
        ANALOG_RANGE_INITIALIZING)
    {
        current_snapshot.range_status =
            ANALOG_RANGE_NORMAL;
    }

    /*
     * A normal measurement cancels any pending abnormal condition and
     * immediately restores the public status to NORMAL.
     */
    if (detected_status == ANALOG_RANGE_NORMAL)
    {
        current_snapshot.range_status =
            ANALOG_RANGE_NORMAL;

        pending_range_status =
            ANALOG_RANGE_NORMAL;

        pending_range_start_ms = 0U;
        pending_range_active = false;

        return;
    }

    /*
     * No further action is required when the confirmed public status already
     * matches the currently detected abnormal condition.
     */
    if (detected_status ==
        current_snapshot.range_status)
    {
        pending_range_active = false;
        return;
    }

    /*
     * Start or restart confirmation when a new abnormal condition appears.
     */
    if ((!pending_range_active) ||
        (pending_range_status != detected_status))
    {
        pending_range_status = detected_status;
        pending_range_start_ms = current_time_ms;
        pending_range_active = true;

        return;
    }

    /*
     * Unsigned subtraction keeps this duration check valid across a tick
     * counter wraparound.
     */
    if ((uint32_t)(
            current_time_ms -
            pending_range_start_ms
        ) >= ANALOG_RANGE_CONFIRMATION_MS)
    {
        current_snapshot.range_status =
            pending_range_status;

        pending_range_active = false;
    }
}

/**
 * @brief Updates the moving-average filter with one completed sample.
 *
 * @param raw_value Newly completed ADC conversion.
 * @param current_time_ms Current HAL system tick.
 */
static void AnalogMonitor_ProcessSample(
    uint16_t raw_value,
    uint32_t current_time_ms
)
{
    current_snapshot.latest_raw = raw_value;

    if (sample_count < ANALOG_FILTER_WINDOW_SIZE)
    {
        /*
         * During startup, no old sample is removed because the filter
         * window has not yet been completely filled.
         */
        sample_buffer[next_sample_index] = raw_value;
        sample_sum += raw_value;
        sample_count++;
    }
    else
    {
        /*
         * Once the filter is full, replace the oldest sample while updating
         * the running sum in constant execution time.
         */
        sample_sum -= sample_buffer[next_sample_index];

        sample_buffer[next_sample_index] = raw_value;

        sample_sum += raw_value;
    }

    next_sample_index++;

    if (next_sample_index >= ANALOG_FILTER_WINDOW_SIZE)
    {
        next_sample_index = 0U;
    }

    current_snapshot.filtered_raw =
        (uint16_t)(sample_sum / sample_count);

    current_snapshot.voltage_mv =
        AnalogMonitor_RawToMillivolts(
            current_snapshot.filtered_raw
        );

    if (sample_count >= ANALOG_FILTER_WINDOW_SIZE)
    {
        /*
         * Threshold evaluation begins only after the complete moving-average
         * window has been filled with real ADC samples.
         */
        current_snapshot.measurement_valid = true;

        AnalogMonitor_UpdateRangeStatus(
            current_time_ms
        );

        /*
         * Fault activation occurs only after the abnormal range has passed
         * the persistence confirmation performed above.
         */
        AnalogMonitor_ActivateConfirmedFault();
    }
    else
    {
        current_snapshot.measurement_valid = false;
        current_snapshot.range_status =
            ANALOG_RANGE_INITIALIZING;

        pending_range_status =
            ANALOG_RANGE_NORMAL;

        pending_range_start_ms = 0U;
        pending_range_active = false;
    }
}

/**
 * @brief Safely retrieves one completed sample shared by the ADC interrupt.
 *
 * Interrupts are disabled only for the few instructions required to copy
 * the sample and clear its availability flag.
 *
 * @param raw_value Destination for the completed ADC result.
 * @return true if a completed sample was available; otherwise false.
 */
static bool AnalogMonitor_TryTakeCompletedSample(
    uint16_t *raw_value
)
{
    bool sample_was_available = false;

    if (raw_value == NULL)
    {
        return false;
    }

    /*
     * Save the previous interrupt state so this function does not
     * accidentally enable interrupts that were already disabled by
     * its caller.
     */
    const uint32_t previous_primask = __get_PRIMASK();

    __disable_irq();

    if (completed_sample_available)
    {
        *raw_value = completed_sample_raw;
        completed_sample_available = false;
        sample_was_available = true;
    }

    if (previous_primask == 0U)
    {
        __enable_irq();
    }

    return sample_was_available;
}

void AnalogMonitor_Init(void)
{
    memset(
        sample_buffer,
        0,
        sizeof(sample_buffer)
    );

    sample_sum = 0U;
    sample_count = 0U;
    next_sample_index = 0U;

    pending_range_status =
        ANALOG_RANGE_NORMAL;

    pending_range_start_ms = 0U;
    pending_range_active = false;

    conversion_in_progress = false;
    completed_sample_available = false;
    completed_sample_raw = 0U;

    /*
     * Recording the current time delays the first conversion by one normal
     * sample period instead of starting it immediately during initialization.
     */
    last_conversion_request_ms = HAL_GetTick();

    current_snapshot.latest_raw = 0U;
    current_snapshot.filtered_raw = 0U;
    current_snapshot.voltage_mv = 0U;
    current_snapshot.range_status =
        ANALOG_RANGE_INITIALIZING;
    current_snapshot.measurement_valid = false;
}

void AnalogMonitor_Process(void)
{
    uint16_t completed_raw = 0U;
    const uint32_t current_time_ms = HAL_GetTick();

    /*
     * Filtering, voltage conversion, range handling, and fault activation
     * are performed in normal application context.
     */
    if (AnalogMonitor_TryTakeCompletedSample(
            &completed_raw))
    {
        AnalogMonitor_ProcessSample(
            completed_raw,
            current_time_ms
        );
    }

    /*
     * Do not request another conversion while ADC1 is still processing the
     * previous request.
     */
    if (conversion_in_progress)
    {
        return;
    }

    /*
     * Unsigned subtraction keeps the interval check valid when the
     * millisecond tick counter eventually wraps around.
     */
    if ((uint32_t)(
            current_time_ms -
            last_conversion_request_ms
        ) < ANALOG_SAMPLE_PERIOD_MS)
    {
        return;
    }

    /*
     * Record the attempt time before calling HAL. If HAL temporarily rejects
     * the request, the application waits for the next normal sample period
     * rather than retrying continuously on every main-loop iteration.
     */
    last_conversion_request_ms = current_time_ms;

    /*
     * Set the busy flag before starting ADC1. The conversion may complete
     * quickly enough for its interrupt callback to run before
     * HAL_ADC_Start_IT() returns.
     */
    conversion_in_progress = true;

    if (HAL_ADC_Start_IT(&hadc1) != HAL_OK)
    {
        /*
         * Restore the idle state if HAL rejected the conversion request.
         */
        conversion_in_progress = false;
    }
}

void AnalogMonitor_HandleConversionComplete(
    uint16_t raw_value
)
{
    /*
     * This function executes in ADC interrupt context. It performs only
     * bounded data transfer; filtering, voltage conversion, range handling,
     * fault handling, and UART output remain in the main loop.
     */
    if (raw_value > ANALOG_ADC_MAX_RAW)
    {
        raw_value = ANALOG_ADC_MAX_RAW;
    }

    /*
     * Store the data before publishing the availability flag so the main
     * loop cannot observe a new flag with an old sample value.
     */
    completed_sample_raw = raw_value;
    completed_sample_available = true;
    conversion_in_progress = false;
}

/**
 * @brief Receives the ADC conversion-complete notification from STM32 HAL.
 *
 * HAL_ADC_IRQHandler() calls this callback after one interrupt-driven ADC1
 * conversion completes.
 *
 * @param hadc ADC peripheral handle supplied by STM32 HAL.
 */
void HAL_ADC_ConvCpltCallback(
    ADC_HandleTypeDef *hadc
)
{
    if ((hadc == NULL) ||
        (hadc->Instance != ADC1))
    {
        return;
    }

    /*
     * Read the ADC data register immediately, then pass only the raw value
     * into AnalogMonitor. All expensive processing remains outside the ISR.
     */
    const uint16_t raw_value =
        (uint16_t)HAL_ADC_GetValue(hadc);

    AnalogMonitor_HandleConversionComplete(
        raw_value
    );
}

/**
 * @brief Receives an ADC error notification from STM32 HAL.
 *
 * Clearing the busy flag prevents one ADC error from permanently stopping
 * future sampling attempts. Detailed ADC error diagnostics can be added in
 * a later implementation stage.
 *
 * @param hadc ADC peripheral handle supplied by STM32 HAL.
 */
void HAL_ADC_ErrorCallback(
    ADC_HandleTypeDef *hadc
)
{
    if ((hadc == NULL) ||
        (hadc->Instance != ADC1))
    {
        return;
    }

    conversion_in_progress = false;
}

bool AnalogMonitor_GetSnapshot(
    AnalogMonitorSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    /*
     * Copy the complete result structure into caller-owned memory. The caller
     * receives a snapshot and cannot modify this module's internal state.
     */
    *snapshot = current_snapshot;

    return true;
}

bool AnalogMonitor_IsInputNormal(void)
{
    /*
     * An uninitialized measurement cannot be considered safe.
     * The filtered measurement must be valid and its confirmed
     * range status must currently be NORMAL.
     */
    return (
        current_snapshot.measurement_valid &&
        (current_snapshot.range_status ==
         ANALOG_RANGE_NORMAL)
    );
}

const char *AnalogMonitor_RangeStatusToString(
    AnalogRangeStatus status
)
{
    switch (status)
    {
        case ANALOG_RANGE_INITIALIZING:
            return "INITIALIZING";

        case ANALOG_RANGE_NORMAL:
            return "NORMAL";

        case ANALOG_RANGE_UNDERVOLTAGE:
            return "UNDERVOLTAGE";

        case ANALOG_RANGE_OVERVOLTAGE:
            return "OVERVOLTAGE";

        default:
            return "UNKNOWN";
    }
}