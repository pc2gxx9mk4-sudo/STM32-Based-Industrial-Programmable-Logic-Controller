/**
 * @file analog_monitor.c
 * @brief Implements profile ADC1 acquisition and channel-zero fault policy.
 */

#include "analog_monitor.h"

#include "adc.h"
#include "controller_hardware_profile.h"
#include "fault_manager.h"
#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ANALOG_MONITOR_COMPATIBILITY_CHANNEL  0U
#define ANALOG_SAMPLE_PERIOD_MS               10U

#ifdef ANALOG_MONITOR_TEST_COUNTER_MAX
#define ANALOG_MONITOR_COUNTER_MAX \
    ANALOG_MONITOR_TEST_COUNTER_MAX
#else
#define ANALOG_MONITOR_COUNTER_MAX UINT32_MAX
#endif

static bool analog_monitor_initialized;
static uint8_t analog_channel_count;
static uint32_t last_conversion_request_ms;

static volatile bool conversion_in_progress;
static volatile bool completed_sequence_available;
static volatile uint16_t
    completed_sequence[ANALOG_INPUT_BANK_MAX_CHANNELS];
static volatile uint32_t conversion_start_failure_count;
static volatile uint32_t adc_error_count;
static volatile uint32_t sample_overrun_count;

#if INDUSTRIAL_CUSTOM_BOARD
static uint16_t adc_dma_sequence[ANALOG_INPUT_BANK_MAX_CHANNELS];
#endif

_Static_assert(
    ANALOG_INPUT_BANK_MAX_CHANNELS <= UINT8_MAX,
    "Analog monitor channel count must fit in uint8_t"
);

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

static bool AnalogMonitor_TryTakeCompletedSequence(
    uint16_t raw_values[ANALOG_INPUT_BANK_MAX_CHANNELS]
)
{
    uint8_t channel;
    bool available = false;
    uint32_t previous_primask;

    if (raw_values == NULL)
    {
        return false;
    }

    previous_primask = __get_PRIMASK();
    __disable_irq();

    if (completed_sequence_available)
    {
        for (channel = 0U;
             channel < analog_channel_count;
             channel++)
        {
            raw_values[channel] = completed_sequence[channel];
        }

        completed_sequence_available = false;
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

static HAL_StatusTypeDef AnalogMonitor_StartAcquisition(void)
{
#if INDUSTRIAL_CUSTOM_BOARD
    return HAL_ADC_Start_DMA(
        &hadc1,
        (uint32_t *)(void *)adc_dma_sequence,
        analog_channel_count
    );
#else
    return HAL_ADC_Start_IT(&hadc1);
#endif
}

bool AnalogMonitor_GetDefaultBankConfiguration(
    AnalogInputBankConfiguration *configuration
)
{
    return
        ControllerHardwareProfile_GetAnalogInputConfiguration(
            configuration
        );
}

bool AnalogMonitor_GetDefaultConfiguration(
    AnalogInputChannelConfiguration *configuration
)
{
    AnalogInputBankConfiguration bank_configuration;

    if ((configuration == NULL) ||
        !AnalogMonitor_GetDefaultBankConfiguration(
            &bank_configuration) ||
        (bank_configuration.channel_count == 0U))
    {
        return false;
    }

    *configuration = bank_configuration.channels[0];
    return true;
}

bool AnalogMonitor_InitWithBankConfiguration(
    const AnalogInputBankConfiguration *configuration
)
{
    const uint32_t now_ms = HAL_GetTick();

    analog_monitor_initialized = false;
    analog_channel_count = 0U;
    last_conversion_request_ms = now_ms;
    conversion_in_progress = false;
    completed_sequence_available = false;
    (void)memset(
        (void *)completed_sequence,
        0,
        sizeof(completed_sequence)
    );
#if INDUSTRIAL_CUSTOM_BOARD
    (void)memset(adc_dma_sequence, 0, sizeof(adc_dma_sequence));
#endif
    conversion_start_failure_count = 0U;
    adc_error_count = 0U;
    sample_overrun_count = 0U;

    if ((configuration == NULL) ||
        (configuration->channel_count !=
         CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT) ||
        !AnalogInputBank_Init(configuration, now_ms))
    {
        return false;
    }

    analog_channel_count = configuration->channel_count;
    analog_monitor_initialized = true;
    return true;
}

bool AnalogMonitor_InitWithConfiguration(
    const AnalogInputChannelConfiguration *configuration
)
{
    AnalogInputBankConfiguration bank_configuration = {0};

    if ((configuration == NULL) ||
        (CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT != 1U))
    {
        analog_monitor_initialized = false;
        return false;
    }

    bank_configuration.channel_count = 1U;
    bank_configuration.channels[0] = *configuration;
    return AnalogMonitor_InitWithBankConfiguration(
        &bank_configuration
    );
}

bool AnalogMonitor_Init(void)
{
    AnalogInputBankConfiguration configuration;

    if (!AnalogMonitor_GetDefaultBankConfiguration(&configuration))
    {
        return false;
    }

    return AnalogMonitor_InitWithBankConfiguration(&configuration);
}

void AnalogMonitor_Process(void)
{
    uint8_t channel;
    uint16_t raw_values[ANALOG_INPUT_BANK_MAX_CHANNELS] = {0};
    AnalogInputChannelSnapshot channel_snapshot;
    const uint32_t now_ms = HAL_GetTick();

    if (!analog_monitor_initialized)
    {
        return;
    }

    if (AnalogMonitor_TryTakeCompletedSequence(raw_values))
    {
        for (channel = 0U;
             channel < analog_channel_count;
             channel++)
        {
            (void)AnalogInputBank_SubmitSample(
                channel,
                raw_values[channel],
                now_ms
            );
        }
    }

    AnalogInputBank_Process(now_ms);

    if (AnalogInputBank_GetChannelSnapshot(
            ANALOG_MONITOR_COMPATIBILITY_CHANNEL,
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

    if (AnalogMonitor_StartAcquisition() != HAL_OK)
    {
        conversion_in_progress = false;
        AnalogMonitor_IncrementCounter(
            &conversion_start_failure_count
        );
    }
}

void AnalogMonitor_HandleSequenceComplete(
    const uint16_t *raw_values,
    uint8_t sample_count
)
{
    uint8_t channel;

    if ((raw_values == NULL) ||
        !analog_monitor_initialized ||
        (sample_count != analog_channel_count))
    {
        conversion_in_progress = false;
        AnalogMonitor_IncrementCounter(&adc_error_count);
        return;
    }

    if (completed_sequence_available)
    {
        AnalogMonitor_IncrementCounter(&sample_overrun_count);
    }

    for (channel = 0U; channel < sample_count; channel++)
    {
        completed_sequence[channel] = raw_values[channel];
    }

    completed_sequence_available = true;
    conversion_in_progress = false;
}

void AnalogMonitor_HandleConversionComplete(uint16_t raw_value)
{
    AnalogMonitor_HandleSequenceComplete(&raw_value, 1U);
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if ((hadc == NULL) ||
        (hadc->Instance != ADC1))
    {
        return;
    }

#if INDUSTRIAL_CUSTOM_BOARD
    AnalogMonitor_HandleSequenceComplete(
        adc_dma_sequence,
        CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT
    );
#else
    {
        const uint16_t raw_value =
            (uint16_t)HAL_ADC_GetValue(hadc);
        AnalogMonitor_HandleConversionComplete(raw_value);
    }
#endif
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
            ANALOG_MONITOR_COMPATIBILITY_CHANNEL,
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
        AnalogInputBank_IsChannelNormal(
            ANALOG_MONITOR_COMPATIBILITY_CHANNEL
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

        case ANALOG_RANGE_STALE:
            return "STALE";

        default:
            return "UNKNOWN";
    }
}
