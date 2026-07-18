/**
 * @file analog_monitor.c
 * @brief Implements the current PA0 acquisition adapter and analog fault policy.
 */

#include "analog_monitor.h"

#include "adc.h"
#include "fault_manager.h"
#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#define ANALOG_MONITOR_CHANNEL             0U
#define ANALOG_SAMPLE_PERIOD_MS            10U
#define ANALOG_ADC_MAX_RAW                 4095U
#define ANALOG_ADC_REFERENCE_MV            3300U
#define ANALOG_VALID_MIN_MV                500
#define ANALOG_VALID_MAX_MV                2800
#define ANALOG_RANGE_CONFIRMATION_MS       100U
#define ANALOG_SAMPLE_STALE_TIMEOUT_MS     100U

#ifdef ANALOG_MONITOR_TEST_COUNTER_MAX
#define ANALOG_MONITOR_COUNTER_MAX \
    ANALOG_MONITOR_TEST_COUNTER_MAX
#else
#define ANALOG_MONITOR_COUNTER_MAX UINT32_MAX
#endif

static bool analog_monitor_initialized;
static uint32_t last_conversion_request_ms;

static volatile bool conversion_in_progress;
static volatile bool completed_sample_available;
static volatile uint16_t completed_sample_raw;
static volatile uint32_t conversion_start_failure_count;
static volatile uint32_t adc_error_count;
static volatile uint32_t sample_overrun_count;

static void AnalogMonitor_IncrementCounter(
    volatile uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter < ANALOG_MONITOR_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static AnalogRangeStatus AnalogMonitor_MapState(
    AnalogInputState state
)
{
    switch (state)
    {
        case ANALOG_INPUT_STATE_NORMAL:
            return ANALOG_RANGE_NORMAL;

        case ANALOG_INPUT_STATE_UNDER_RANGE:
            return ANALOG_RANGE_UNDERVOLTAGE;

        case ANALOG_INPUT_STATE_OVER_RANGE:
            return ANALOG_RANGE_OVERVOLTAGE;

        case ANALOG_INPUT_STATE_STALE:
            return ANALOG_RANGE_STALE;

        case ANALOG_INPUT_STATE_INITIALIZING:
        default:
            return ANALOG_RANGE_INITIALIZING;
    }
}

static bool AnalogMonitor_TryTakeCompletedSample(
    uint16_t *raw_value
)
{
    bool available = false;
    uint32_t previous_primask;

    if (raw_value == NULL)
    {
        return false;
    }

    previous_primask = __get_PRIMASK();
    __disable_irq();

    if (completed_sample_available)
    {
        *raw_value = completed_sample_raw;
        completed_sample_available = false;
        available = true;
    }

    if (previous_primask == 0U)
    {
        __enable_irq();
    }

    return available;
}

static void AnalogMonitor_ApplyFaultPolicy(
    const AnalogInputChannelSnapshot *snapshot
)
{
    FaultId requested_fault = FAULT_NONE;

    if (snapshot == NULL)
    {
        return;
    }

    if (snapshot->measurement_valid)
    {
        if (snapshot->state == ANALOG_INPUT_STATE_UNDER_RANGE)
        {
            requested_fault = FAULT_ANALOG_UNDERVOLTAGE;
        }
        else if (snapshot->state == ANALOG_INPUT_STATE_OVER_RANGE)
        {
            requested_fault = FAULT_ANALOG_OVERVOLTAGE;
        }
    }
    else if (snapshot->ever_valid &&
             (snapshot->state == ANALOG_INPUT_STATE_STALE))
    {
        requested_fault = FAULT_ANALOG_MEASUREMENT_INVALID;
    }

    if ((requested_fault != FAULT_NONE) &&
        !FaultManager_IsActive())
    {
        (void)FaultManager_Activate(requested_fault);
    }
}

bool AnalogMonitor_GetDefaultConfiguration(
    AnalogInputChannelConfiguration *configuration
)
{
    if (configuration == NULL)
    {
        return false;
    }

    *configuration = (AnalogInputChannelConfiguration)
    {
        .unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
        .adc_max_raw = ANALOG_ADC_MAX_RAW,
        .gain_numerator = ANALOG_ADC_REFERENCE_MV,
        .gain_denominator = ANALOG_ADC_MAX_RAW,
        .offset = 0,
        .normal_min = ANALOG_VALID_MIN_MV,
        .normal_max = ANALOG_VALID_MAX_MV,
        .confirmation_ms = ANALOG_RANGE_CONFIRMATION_MS,
        .stale_timeout_ms = ANALOG_SAMPLE_STALE_TIMEOUT_MS
    };

    return true;
}

bool AnalogMonitor_InitWithConfiguration(
    const AnalogInputChannelConfiguration *configuration
)
{
    const uint32_t now_ms = HAL_GetTick();
    AnalogInputBankConfiguration bank_configuration = {0};

    if (configuration == NULL)
    {
        analog_monitor_initialized = false;
        return false;
    }

    bank_configuration.channel_count = 1U;
    bank_configuration.channels[0] = *configuration;

    analog_monitor_initialized = false;
    last_conversion_request_ms = now_ms;
    conversion_in_progress = false;
    completed_sample_available = false;
    completed_sample_raw = 0U;
    conversion_start_failure_count = 0U;
    adc_error_count = 0U;
    sample_overrun_count = 0U;

    if (!AnalogInputBank_Init(&bank_configuration, now_ms))
    {
        return false;
    }

    analog_monitor_initialized = true;
    return true;
}

bool AnalogMonitor_Init(void)
{
    AnalogInputChannelConfiguration configuration;

    if (!AnalogMonitor_GetDefaultConfiguration(&configuration))
    {
        return false;
    }

    return AnalogMonitor_InitWithConfiguration(&configuration);
}

void AnalogMonitor_Process(void)
{
    uint16_t completed_raw;
    AnalogInputChannelSnapshot channel_snapshot;
    const uint32_t now_ms = HAL_GetTick();

    if (!analog_monitor_initialized)
    {
        return;
    }

    if (AnalogMonitor_TryTakeCompletedSample(&completed_raw))
    {
        (void)AnalogInputBank_SubmitSample(
            ANALOG_MONITOR_CHANNEL,
            completed_raw,
            now_ms
        );
    }

    AnalogInputBank_Process(now_ms);

    if (AnalogInputBank_GetChannelSnapshot(
            ANALOG_MONITOR_CHANNEL,
            &channel_snapshot))
    {
        AnalogMonitor_ApplyFaultPolicy(&channel_snapshot);
    }

    if (conversion_in_progress ||
        ((uint32_t)(now_ms - last_conversion_request_ms) <
         ANALOG_SAMPLE_PERIOD_MS))
    {
        return;
    }

    last_conversion_request_ms = now_ms;
    conversion_in_progress = true;

    if (HAL_ADC_Start_IT(&hadc1) != HAL_OK)
    {
        conversion_in_progress = false;
        AnalogMonitor_IncrementCounter(
            &conversion_start_failure_count
        );
    }
}

void AnalogMonitor_HandleConversionComplete(uint16_t raw_value)
{
    if (completed_sample_available)
    {
        AnalogMonitor_IncrementCounter(&sample_overrun_count);
    }

    completed_sample_raw = raw_value;
    completed_sample_available = true;
    conversion_in_progress = false;
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    uint16_t raw_value;

    if ((hadc == NULL) ||
        (hadc->Instance != ADC1))
    {
        return;
    }

    raw_value = (uint16_t)HAL_ADC_GetValue(hadc);
    AnalogMonitor_HandleConversionComplete(raw_value);
}

void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)
{
    if ((hadc == NULL) ||
        (hadc->Instance != ADC1))
    {
        return;
    }

    conversion_in_progress = false;
    AnalogMonitor_IncrementCounter(&adc_error_count);
}

bool AnalogMonitor_GetSnapshot(AnalogMonitorSnapshot *snapshot)
{
    AnalogInputChannelSnapshot channel_snapshot;

    if ((snapshot == NULL) ||
        !analog_monitor_initialized ||
        !AnalogInputBank_GetChannelSnapshot(
            ANALOG_MONITOR_CHANNEL,
            &channel_snapshot))
    {
        return false;
    }

    snapshot->latest_raw = channel_snapshot.latest_raw;
    snapshot->filtered_raw = channel_snapshot.filtered_raw;
    snapshot->voltage_mv =
        channel_snapshot.engineering_value > 0 ?
            (uint32_t)channel_snapshot.engineering_value :
            0U;
    snapshot->range_status =
        AnalogMonitor_MapState(channel_snapshot.state);
    snapshot->measurement_valid =
        channel_snapshot.measurement_valid;
    snapshot->ready = true;
    snapshot->ever_valid = channel_snapshot.ever_valid;
    snapshot->accepted_sample_count =
        channel_snapshot.accepted_sample_count;
    snapshot->rejected_sample_count =
        channel_snapshot.rejected_sample_count;
    snapshot->stale_count = channel_snapshot.stale_count;
    snapshot->recovery_count = channel_snapshot.recovery_count;
    snapshot->conversion_start_failure_count =
        conversion_start_failure_count;
    snapshot->adc_error_count = adc_error_count;
    snapshot->sample_overrun_count = sample_overrun_count;

    return true;
}

bool AnalogMonitor_GetBankSnapshot(AnalogInputBankSnapshot *snapshot)
{
    if (!analog_monitor_initialized)
    {
        return false;
    }

    return AnalogInputBank_GetSnapshot(snapshot);
}

bool AnalogMonitor_IsReady(void)
{
    return analog_monitor_initialized;
}

bool AnalogMonitor_IsInputNormal(void)
{
    return
        analog_monitor_initialized &&
        AnalogInputBank_IsChannelNormal(ANALOG_MONITOR_CHANNEL);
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

        case ANALOG_RANGE_STALE:
            return "STALE";

        default:
            return "UNKNOWN";
    }
}
