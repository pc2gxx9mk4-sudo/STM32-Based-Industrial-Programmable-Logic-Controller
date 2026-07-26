/**
 * @file analog_monitor_host_test.c
 * @brief Host integration tests for the current PA0 analog adapter.
 */

#include "adc.h"
#include "analog_monitor.h"
#include "controller_hardware_profile.h"
#include "fault_manager.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

ADC_TypeDef host_adc1_instance;
ADC_HandleTypeDef hadc1 = {.Instance = &host_adc1_instance};
static ADC_TypeDef host_other_adc_instance;

static uint32_t host_tick_ms;
static HAL_StatusTypeDef host_start_result;
static uint32_t host_start_call_count;
static uint32_t host_adc_value;
static bool host_interrupts_disabled;
static bool host_fault_active;
static FaultId host_last_fault;
static uint32_t host_fault_activation_count;
static uint32_t host_assertion_count;
static uint32_t host_failure_count;

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *handle);
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *handle);

static void HostExpect(bool condition, const char *expression, int line)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf("FAIL line %d: %s\n", line, expression);
    }
}

#define HOST_EXPECT(expression) \
    HostExpect((expression), #expression, __LINE__)

uint32_t HAL_GetTick(void)
{
    return host_tick_ms;
}

uint32_t __get_PRIMASK(void)
{
    return host_interrupts_disabled ? 1U : 0U;
}

void __disable_irq(void)
{
    host_interrupts_disabled = true;
}

void __enable_irq(void)
{
    host_interrupts_disabled = false;
}

HAL_StatusTypeDef HAL_ADC_Start_IT(ADC_HandleTypeDef *handle)
{
    HOST_EXPECT(handle == &hadc1);
    host_start_call_count++;
    return host_start_result;
}

uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *handle)
{
    HOST_EXPECT(handle == &hadc1);
    return host_adc_value;
}

bool FaultManager_IsActive(void)
{
    return host_fault_active;
}

bool FaultManager_Activate(FaultId fault)
{
    if (host_fault_active || (fault == FAULT_NONE))
    {
        return false;
    }

    host_fault_active = true;
    host_last_fault = fault;
    host_fault_activation_count++;
    return true;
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
        .channel_count = 1U,
        .channels =
        {
            {
                .unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
                .adc_max_raw = 4095U,
                .gain_numerator = 3300U,
                .gain_denominator = 4095U,
                .offset = 0,
                .normal_min = 500,
                .normal_max = 2800,
                .confirmation_ms = 100U,
                .stale_timeout_ms = 100U
            }
        }
    };
    return true;
}

static void HostReset(uint32_t initial_tick_ms)
{
    host_tick_ms = initial_tick_ms;
    host_start_result = HAL_OK;
    host_start_call_count = 0U;
    host_adc_value = 0U;
    host_interrupts_disabled = false;
    host_fault_active = false;
    host_last_fault = FAULT_NONE;
    host_fault_activation_count = 0U;
    hadc1.Instance = ADC1;
    HOST_EXPECT(AnalogMonitor_Init());
}

static void HostCompleteSample(uint16_t raw_value)
{
    host_tick_ms += 10U;
    AnalogMonitor_Process();
    host_adc_value = raw_value;
    HAL_ADC_ConvCpltCallback(&hadc1);
    AnalogMonitor_Process();
}

static void HostFill(uint16_t raw_value, uint8_t count)
{
    uint8_t index;

    for (index = 0U; index < count; index++)
    {
        HostCompleteSample(raw_value);
    }
}

static AnalogMonitorSnapshot HostSnapshot(void)
{
    AnalogMonitorSnapshot snapshot = {0};

    HOST_EXPECT(AnalogMonitor_GetSnapshot(&snapshot));
    return snapshot;
}

static void TestInitializationAndScheduling(void)
{
    AnalogMonitorSnapshot snapshot;
    AnalogInputBankSnapshot bank;

    HostReset(100U);
    HOST_EXPECT(AnalogMonitor_IsReady());
    HOST_EXPECT(AnalogMonitor_GetBankSnapshot(&bank));
    HOST_EXPECT(bank.channel_count == 1U);
    HOST_EXPECT(
        bank.channels[0].unit == ANALOG_INPUT_UNIT_MILLIVOLTS
    );
    HOST_EXPECT(!AnalogMonitor_GetSnapshot(NULL));
    HOST_EXPECT(!AnalogMonitor_GetBankSnapshot(NULL));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.range_status == ANALOG_RANGE_INITIALIZING);
    HOST_EXPECT(!snapshot.measurement_valid);

    host_tick_ms = 109U;
    AnalogMonitor_Process();
    HOST_EXPECT(host_start_call_count == 0U);
    host_tick_ms = 110U;
    AnalogMonitor_Process();
    HOST_EXPECT(host_start_call_count == 1U);
    AnalogMonitor_Process();
    HOST_EXPECT(host_start_call_count == 1U);
}

static void TestStartFailureIsPeriodic(void)
{
    AnalogMonitorSnapshot snapshot;

    HostReset(0U);
    host_start_result = HAL_ERROR;
    host_tick_ms = 10U;
    AnalogMonitor_Process();
    AnalogMonitor_Process();
    host_tick_ms = 19U;
    AnalogMonitor_Process();
    HOST_EXPECT(host_start_call_count == 1U);
    host_tick_ms = 20U;
    AnalogMonitor_Process();
    HOST_EXPECT(host_start_call_count == 2U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.conversion_start_failure_count == 2U);
}

static void TestCallbackBoundaryAndCompatibility(void)
{
    ADC_HandleTypeDef other = {.Instance = &host_other_adc_instance};
    AnalogMonitorSnapshot snapshot;

    HostReset(0U);
    HAL_ADC_ConvCpltCallback(NULL);
    HAL_ADC_ConvCpltCallback(&other);
    HOST_EXPECT(HostSnapshot().accepted_sample_count == 0U);

    HostFill(2048U, 16U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.latest_raw == 2048U);
    HOST_EXPECT(snapshot.filtered_raw == 2048U);
    HOST_EXPECT(snapshot.voltage_mv == 1650U);
    HOST_EXPECT(snapshot.measurement_valid);
    HOST_EXPECT(snapshot.ever_valid);
    HOST_EXPECT(snapshot.range_status == ANALOG_RANGE_NORMAL);
    HOST_EXPECT(snapshot.accepted_sample_count == 16U);
    HOST_EXPECT(AnalogMonitor_IsInputNormal());
}

static void TestUnderAndOverFaults(void)
{
    HostReset(0U);
    HostFill(2048U, 16U);
    HostFill(0U, 24U);
    HOST_EXPECT(host_fault_active);
    HOST_EXPECT(host_last_fault == FAULT_ANALOG_UNDERVOLTAGE);
    HOST_EXPECT(host_fault_activation_count == 1U);

    HostReset(0U);
    HostFill(2048U, 16U);
    HostFill(4095U, 24U);
    HOST_EXPECT(host_fault_active);
    HOST_EXPECT(host_last_fault == FAULT_ANALOG_OVERVOLTAGE);
    HOST_EXPECT(host_fault_activation_count == 1U);
}

static void TestStartupAndPostValidStalePolicy(void)
{
    AnalogMonitorSnapshot snapshot;

    HostReset(0U);
    host_tick_ms = 100U;
    AnalogMonitor_Process();
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.range_status == ANALOG_RANGE_STALE);
    HOST_EXPECT(!snapshot.ever_valid);
    HOST_EXPECT(!host_fault_active);

    HostReset(0U);
    HostFill(2048U, 16U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.measurement_valid);
    host_tick_ms += 100U;
    AnalogMonitor_Process();
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.range_status == ANALOG_RANGE_STALE);
    HOST_EXPECT(!snapshot.measurement_valid);
    HOST_EXPECT(snapshot.ever_valid);
    HOST_EXPECT(host_fault_active);
    HOST_EXPECT(
        host_last_fault == FAULT_ANALOG_MEASUREMENT_INVALID
    );
    HOST_EXPECT(host_fault_activation_count == 1U);
    HOST_EXPECT(!AnalogMonitor_IsInputNormal());
}

static void TestStaleRecoveryRequiresFullWindow(void)
{
    AnalogMonitorSnapshot snapshot;

    HostReset(0U);
    HostFill(2048U, 16U);
    host_tick_ms += 100U;
    AnalogMonitor_Process();
    host_fault_active = false;
    host_last_fault = FAULT_NONE;

    HostCompleteSample(2048U);
    snapshot = HostSnapshot();
    HOST_EXPECT(!snapshot.measurement_valid);
    HOST_EXPECT(snapshot.range_status == ANALOG_RANGE_INITIALIZING);
    HostFill(2048U, 15U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.measurement_valid);
    HOST_EXPECT(snapshot.range_status == ANALOG_RANGE_NORMAL);
    HOST_EXPECT(snapshot.recovery_count == 1U);
}

static void TestErrorsOverrunAndCounterSaturation(void)
{
    AnalogMonitorSnapshot snapshot;

    HostReset(0U);
    host_tick_ms = 10U;
    AnalogMonitor_Process();
    HAL_ADC_ErrorCallback(NULL);
    {
        ADC_HandleTypeDef other = {.Instance = &host_other_adc_instance};
        HAL_ADC_ErrorCallback(&other);
    }
    HAL_ADC_ErrorCallback(&hadc1);
    HAL_ADC_ErrorCallback(&hadc1);
    HAL_ADC_ErrorCallback(&hadc1);

    AnalogMonitor_HandleConversionComplete(5000U);
    AnalogMonitor_HandleConversionComplete(5001U);
    AnalogMonitor_HandleConversionComplete(5002U);
    AnalogMonitor_HandleConversionComplete(5003U);
    AnalogMonitor_Process();

    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.adc_error_count == 2U);
    HOST_EXPECT(snapshot.sample_overrun_count == 2U);
    HOST_EXPECT(snapshot.latest_raw == 0U);
    HOST_EXPECT(snapshot.rejected_sample_count == 1U);
}

static void TestTickWraparoundScheduling(void)
{
    HostReset(UINT32_MAX - 5U);
    host_tick_ms = 3U;
    AnalogMonitor_Process();
    HOST_EXPECT(host_start_call_count == 0U);
    host_tick_ms = 4U;
    AnalogMonitor_Process();
    HOST_EXPECT(host_start_call_count == 1U);
}

static void TestRuntimeChannelConfiguration(void)
{
    AnalogInputChannelConfiguration configuration;
    AnalogMonitorSnapshot snapshot;

    host_tick_ms = 0U;
    host_start_result = HAL_OK;
    host_start_call_count = 0U;
    host_adc_value = 0U;
    host_interrupts_disabled = false;
    host_fault_active = false;
    host_last_fault = FAULT_NONE;
    host_fault_activation_count = 0U;
    hadc1.Instance = ADC1;

    HOST_EXPECT(AnalogMonitor_GetDefaultConfiguration(&configuration));
    HOST_EXPECT(configuration.gain_numerator == 3300U);
    HOST_EXPECT(configuration.gain_denominator == 4095U);
    HOST_EXPECT(configuration.normal_min == 500);
    HOST_EXPECT(configuration.normal_max == 2800);
    HOST_EXPECT(!AnalogMonitor_GetDefaultConfiguration(NULL));

    configuration.gain_numerator = 3000U;
    configuration.offset = 100;
    configuration.normal_min = 100;
    configuration.normal_max = 2000;
    configuration.confirmation_ms = 50U;
    configuration.stale_timeout_ms = 200U;
    HOST_EXPECT(AnalogMonitor_InitWithConfiguration(&configuration));
    HostFill(2048U, 16U);
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.measurement_valid);
    HOST_EXPECT(snapshot.filtered_raw == 2048U);
    HOST_EXPECT(snapshot.voltage_mv == 1600U);
    HOST_EXPECT(snapshot.range_status == ANALOG_RANGE_NORMAL);

    HOST_EXPECT(!AnalogMonitor_InitWithConfiguration(NULL));
    HOST_EXPECT(!AnalogMonitor_IsReady());
}

static void RunTest(const char *name, void (*test_function)(void))
{
    const uint32_t failures_before = host_failure_count;

    test_function();
    (void)printf(
        "%s: %s\n",
        name,
        host_failure_count == failures_before ? "PASS" : "FAIL"
    );
}

int main(void)
{
    RunTest("initialization_scheduling", TestInitializationAndScheduling);
    RunTest("start_failure_periodic", TestStartFailureIsPeriodic);
    RunTest("callback_compatibility", TestCallbackBoundaryAndCompatibility);
    RunTest("under_over_faults", TestUnderAndOverFaults);
    RunTest("startup_postvalid_stale", TestStartupAndPostValidStalePolicy);
    RunTest("stale_recovery", TestStaleRecoveryRequiresFullWindow);
    RunTest("errors_overrun_saturation", TestErrorsOverrunAndCounterSaturation);
    RunTest("tick_wraparound", TestTickWraparoundScheduling);
    RunTest("runtime_channel_configuration", TestRuntimeChannelConfiguration);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
