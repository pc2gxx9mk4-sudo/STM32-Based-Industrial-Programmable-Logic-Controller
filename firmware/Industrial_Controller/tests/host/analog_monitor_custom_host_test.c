/**
 * @file analog_monitor_custom_host_test.c
 * @brief Host coverage for the custom two-rank ADC1 DMA adapter.
 */

#include "adc.h"
#include "analog_monitor.h"
#include "controller_hardware_profile.h"
#include "fault_manager.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

ADC_TypeDef host_adc1_instance;
DMA_HandleTypeDef host_adc_dma;
ADC_HandleTypeDef hadc1 = {.Instance = &host_adc1_instance};

static uint32_t tick_ms;
static HAL_StatusTypeDef start_result;
static uint16_t *dma_samples;
static uint32_t dma_length;
static uint32_t start_count;
static bool interrupts_disabled;
static bool fault_active;
static FaultId last_fault;
static uint32_t assertion_count;
static uint32_t failure_count;

#define EXPECT(expression) HostExpect((expression), #expression, __LINE__)

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *handle);
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *handle);

static void HostExpect(bool condition, const char *expression, int line)
{
    assertion_count++;
    if (!condition)
    {
        failure_count++;
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}

uint32_t HAL_GetTick(void)
{
    return tick_ms;
}

uint32_t __get_PRIMASK(void)
{
    return interrupts_disabled ? 1U : 0U;
}

void __disable_irq(void)
{
    interrupts_disabled = true;
}

void __enable_irq(void)
{
    interrupts_disabled = false;
}

HAL_StatusTypeDef HAL_ADC_Start_DMA(
    ADC_HandleTypeDef *handle,
    uint32_t *data,
    uint32_t length
)
{
    EXPECT(handle == &hadc1);
    dma_samples = (uint16_t *)(void *)data;
    dma_length = length;
    start_count++;
    return start_result;
}

HAL_StatusTypeDef HAL_ADC_Start_IT(ADC_HandleTypeDef *handle)
{
    (void)handle;
    return HAL_ERROR;
}

uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *handle)
{
    (void)handle;
    return 0U;
}

bool ControllerHardwareProfile_GetAnalogInputConfiguration(
    AnalogInputBankConfiguration *configuration
)
{
    if (configuration == NULL)
    {
        return false;
    }
    *configuration = (AnalogInputBankConfiguration)
    {
        .channel_count = 2U,
        .channels =
        {
            {
                .unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
                .adc_max_raw = 4095U,
                .gain_numerator = 13200U,
                .gain_denominator = 4095U,
                .normal_min = 0,
                .normal_max = 10500,
                .confirmation_ms = 100U,
                .stale_timeout_ms = 100U
            },
            {
                .unit = ANALOG_INPUT_UNIT_MICROAMPS,
                .adc_max_raw = 4095U,
                .gain_numerator = 27500U,
                .gain_denominator = 4095U,
                .normal_min = 3600,
                .normal_max = 21000,
                .confirmation_ms = 100U,
                .stale_timeout_ms = 100U
            }
        }
    };
    return true;
}

bool FaultManager_IsActive(void)
{
    return fault_active;
}

bool FaultManager_Activate(FaultId fault)
{
    if (fault_active || (fault == FAULT_NONE))
    {
        return false;
    }
    fault_active = true;
    last_fault = fault;
    return true;
}

static void HostReset(void)
{
    tick_ms = 0U;
    start_result = HAL_OK;
    dma_samples = NULL;
    dma_length = 0U;
    start_count = 0U;
    interrupts_disabled = false;
    fault_active = false;
    last_fault = FAULT_NONE;
    hadc1.Instance = ADC1;
    hadc1.DMA_Handle = &host_adc_dma;
    EXPECT(AnalogMonitor_Init());
}

static void HostCompletePair(uint16_t channel_zero, uint16_t channel_one)
{
    tick_ms += 10U;
    AnalogMonitor_Process();
    EXPECT(dma_samples != NULL);
    EXPECT(dma_length == 2U);
    dma_samples[0] = channel_zero;
    dma_samples[1] = channel_one;
    HAL_ADC_ConvCpltCallback(&hadc1);
    AnalogMonitor_Process();
}

static void TestTwoChannelAcquisitionAndCompatibility(void)
{
    AnalogInputBankSnapshot snapshot;
    uint8_t index;

    HostReset();
    for (index = 0U; index < 16U; index++)
    {
        HostCompletePair(2048U, 715U);
    }
    EXPECT(AnalogMonitor_GetBankSnapshot(&snapshot));
    EXPECT(snapshot.channel_count == 2U);
    EXPECT(snapshot.channels[0].measurement_valid);
    EXPECT(snapshot.channels[1].measurement_valid);
    EXPECT(snapshot.channels[0].engineering_value == 6602);
    EXPECT(snapshot.channels[1].engineering_value == 4802);
    EXPECT(AnalogMonitor_IsInputNormal());
    EXPECT(start_count == 16U);
}

static void TestChannelOneDoesNotInventGlobalFault(void)
{
    uint8_t index;

    HostReset();
    for (index = 0U; index < 16U; index++)
    {
        HostCompletePair(2048U, 715U);
    }
    for (index = 0U; index < 28U; index++)
    {
        HostCompletePair(2048U, 4095U);
    }
    EXPECT(!fault_active);
    EXPECT(last_fault == FAULT_NONE);
    EXPECT(AnalogMonitor_IsInputNormal());
}

static void TestOverrunStartErrorAndInvalidSequence(void)
{
    AnalogMonitorSnapshot snapshot;
    const uint16_t invalid_pair[1] = {1U};

    HostReset();
    tick_ms = 10U;
    AnalogMonitor_Process();
    dma_samples[0] = 100U;
    dma_samples[1] = 700U;
    HAL_ADC_ConvCpltCallback(&hadc1);
    dma_samples[0] = 200U;
    dma_samples[1] = 800U;
    HAL_ADC_ConvCpltCallback(&hadc1);
    AnalogMonitor_Process();
    AnalogMonitor_HandleSequenceComplete(invalid_pair, 1U);
    HAL_ADC_ErrorCallback(&hadc1);

    start_result = HAL_ERROR;
    tick_ms += 10U;
    AnalogMonitor_Process();
    EXPECT(AnalogMonitor_GetSnapshot(&snapshot));
    EXPECT(snapshot.sample_overrun_count == 1U);
    EXPECT(snapshot.adc_error_count == 2U);
    EXPECT(snapshot.conversion_start_failure_count == 1U);
}

int main(void)
{
    TestTwoChannelAcquisitionAndCompatibility();
    TestChannelOneDoesNotInventGlobalFault();
    TestOverrunStartErrorAndInvalidSequence();
    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)assertion_count,
        (unsigned long)failure_count
    );
    return failure_count == 0U ? 0 : 1;
}
