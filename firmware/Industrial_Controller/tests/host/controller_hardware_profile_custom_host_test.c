/**
 * @file controller_hardware_profile_custom_host_test.c
 * @brief Host coverage for the generated STM32F446VE board boundary.
 */

#include "controller_hardware_profile.h"

#include "adc.h"
#include "can.h"
#include "main.h"
#include "tim.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

GPIO_TypeDef host_gpio_a;
GPIO_TypeDef host_gpio_b;
GPIO_TypeDef host_gpio_c;
ADC_TypeDef host_adc1_instance;
DMA_Stream_TypeDef host_dma2_stream0_instance;
DMA_HandleTypeDef host_adc_dma;
ADC_HandleTypeDef hadc1;
CAN_TypeDef host_can1_instance;
CAN_HandleTypeDef hcan1;
TIM_TypeDef host_tim8_instance;
TIM_TypeDef host_tim1_instance;
TIM_HandleTypeDef htim8;
TIM_HandleTypeDef htim1;

static uint16_t high_pins_a;
static uint16_t high_pins_b;
static uint16_t high_pins_c;
static uint32_t assertion_count;
static uint32_t failure_count;

#define EXPECT(expression) \
    HostExpect((expression), #expression, __LINE__)

static void HostExpect(bool condition, const char *expression, int line)
{
    assertion_count++;
    if (!condition)
    {
        failure_count++;
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}

static uint16_t *HostPortLevels(GPIO_TypeDef *port)
{
    if (port == &host_gpio_a)
    {
        return &high_pins_a;
    }
    if (port == &host_gpio_b)
    {
        return &high_pins_b;
    }
    if (port == &host_gpio_c)
    {
        return &high_pins_c;
    }
    return NULL;
}

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{
    uint16_t *levels = HostPortLevels(port);
    EXPECT(levels != NULL);
    return ((levels != NULL) && ((*levels & pin) != 0U)) ?
        GPIO_PIN_SET : GPIO_PIN_RESET;
}

void HAL_GPIO_WritePin(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState state
)
{
    uint16_t *levels = HostPortLevels(port);
    EXPECT(levels != NULL);
    if (levels == NULL)
    {
        return;
    }
    if (state == GPIO_PIN_SET)
    {
        *levels |= pin;
    }
    else
    {
        *levels &= (uint16_t)~pin;
    }
}

static void HostResetGeneratedConfiguration(void)
{
    high_pins_a = 0U;
    high_pins_b = OUTPUT_DRIVER_NFAULT_Pin;
    high_pins_c = SERVICE_INPUT_Pin;

    hadc1.Instance = ADC1;
    hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
    hadc1.Init.Resolution = ADC_RESOLUTION_12B;
    hadc1.Init.ScanConvMode = ENABLE;
    hadc1.Init.ContinuousConvMode = DISABLE;
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    hadc1.Init.NbrOfConversion = 2U;
    hadc1.Init.DMAContinuousRequests = DISABLE;
    hadc1.Init.EOCSelection = ADC_EOC_SEQ_CONV;
    hadc1.DMA_Handle = &host_adc_dma;
    host_adc_dma.Instance = DMA2_Stream0;
    host_adc_dma.Init.Channel = DMA_CHANNEL_0;
    host_adc_dma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    host_adc_dma.Init.PeriphInc = DMA_PINC_DISABLE;
    host_adc_dma.Init.MemInc = DMA_MINC_ENABLE;
    host_adc_dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    host_adc_dma.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    host_adc_dma.Init.Mode = DMA_NORMAL;
    host_adc_dma.Init.Priority = DMA_PRIORITY_LOW;
    host_adc_dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    host_adc_dma.Init.FIFOThreshold = DMA_FIFO_THRESHOLD_FULL;
    host_adc_dma.Init.MemBurst = DMA_MBURST_SINGLE;
    host_adc_dma.Init.PeriphBurst = DMA_PBURST_SINGLE;

    htim8.Instance = TIM8;
    htim8.Init.Prescaler = 0U;
    htim8.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim8.Init.Period = 4199U;
    htim8.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim8.Init.RepetitionCounter = 0U;
    htim8.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    htim1.Instance = TIM1;
    htim1.Init.Prescaler = 0U;
    htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim1.Init.Period = 4199U;
    htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim1.Init.RepetitionCounter = 0U;
    htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;

    hcan1.Instance = CAN1;
    hcan1.Init.Prescaler = 6U;
    hcan1.Init.Mode = CAN_MODE_NORMAL;
    hcan1.Init.SyncJumpWidth = CAN_SJW_1TQ;
    hcan1.Init.TimeSeg1 = CAN_BS1_11TQ;
    hcan1.Init.TimeSeg2 = CAN_BS2_2TQ;
    hcan1.Init.TimeTriggeredMode = DISABLE;
    hcan1.Init.AutoBusOff = ENABLE;
    hcan1.Init.AutoWakeUp = DISABLE;
    hcan1.Init.AutoRetransmission = ENABLE;
    hcan1.Init.ReceiveFifoLocked = DISABLE;
    hcan1.Init.TransmitFifoPriority = DISABLE;
}

static void TestIdentityConfigurationAndValidation(void)
{
    AnalogInputBankConfiguration analog;

    HostResetGeneratedConfiguration();
    EXPECT(ControllerHardwareProfile_IsCustomBoard());
    EXPECT(strcmp(
        ControllerHardwareProfile_GetName(),
        "STM32F446VE_CUSTOM_PCB") == 0);
    EXPECT(ControllerHardwareProfile_ValidateGeneratedConfiguration());
    EXPECT(ControllerHardwareProfile_GetAnalogInputConfiguration(&analog));
    EXPECT(analog.channel_count == 2U);
    EXPECT(analog.channels[0].unit == ANALOG_INPUT_UNIT_MILLIVOLTS);
    EXPECT(analog.channels[0].gain_numerator == 13200U);
    EXPECT(analog.channels[1].unit == ANALOG_INPUT_UNIT_MICROAMPS);
    EXPECT(analog.channels[1].gain_numerator == 27500U);
    EXPECT(!ControllerHardwareProfile_GetAnalogInputConfiguration(NULL));

    htim1.Init.Period = 4200U;
    EXPECT(!ControllerHardwareProfile_ValidateGeneratedConfiguration());
    htim1.Init.Period = 4199U;
    hadc1.DMA_Handle = NULL;
    EXPECT(!ControllerHardwareProfile_ValidateGeneratedConfiguration());
    hadc1.DMA_Handle = &host_adc_dma;
    host_adc_dma.Init.Mode = DMA_CIRCULAR;
    EXPECT(!ControllerHardwareProfile_ValidateGeneratedConfiguration());
    host_adc_dma.Init.Mode = DMA_NORMAL;
    htim8.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    EXPECT(!ControllerHardwareProfile_ValidateGeneratedConfiguration());
    htim8.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    hcan1.Init.Mode = CAN_MODE_LOOPBACK;
    EXPECT(!ControllerHardwareProfile_ValidateGeneratedConfiguration());
    hcan1.Init.Mode = CAN_MODE_NORMAL;
    hcan1.Init.Prescaler = 7U;
    EXPECT(!ControllerHardwareProfile_ValidateGeneratedConfiguration());
    hcan1.Init.Prescaler = 6U;
    hcan1.Init.AutoWakeUp = ENABLE;
    EXPECT(!ControllerHardwareProfile_ValidateGeneratedConfiguration());
}

static void TestDigitalInputsAndService(void)
{
    DigitalInputBankConfiguration inputs;
    bool level_high = false;
    bool asserted = false;

    HostResetGeneratedConfiguration();
    EXPECT(ControllerHardwareProfile_GetDigitalInputConfiguration(&inputs));
    EXPECT(inputs.channel_count == 4U);
    EXPECT(inputs.channels[0].polarity == DIGITAL_INPUT_ACTIVE_LOW);
    EXPECT(inputs.channels[1].polarity == DIGITAL_INPUT_ACTIVE_HIGH);
    high_pins_c |= DIGITAL_INPUT_3_Pin;
    EXPECT(inputs.read(NULL, 2U, &level_high));
    EXPECT(level_high);
    EXPECT(!inputs.read(NULL, 4U, &level_high));
    EXPECT(!inputs.read(NULL, 0U, NULL));

    EXPECT(ControllerHardwareProfile_HasServiceInput());
    EXPECT(ControllerHardwareProfile_ReadServiceRequest(&asserted));
    EXPECT(!asserted);
    high_pins_c &= (uint16_t)~SERVICE_INPUT_Pin;
    EXPECT(ControllerHardwareProfile_ReadServiceRequest(&asserted));
    EXPECT(asserted);
    EXPECT(!ControllerHardwareProfile_ReadServiceRequest(NULL));
}

static void TestDigitalOutputsAndIndicators(void)
{
    DigitalOutputBankConfiguration outputs;
    bool fault_active = true;

    HostResetGeneratedConfiguration();
    EXPECT(ControllerHardwareProfile_GetDigitalOutputConfiguration(&outputs));
    EXPECT(outputs.channel_count == 2U);
    EXPECT(outputs.set_driver_enabled != NULL);
    EXPECT(outputs.read_driver_fault != NULL);
    EXPECT(!ControllerHardwareProfile_UsesAutomaticOutputRequest());

    EXPECT(outputs.write_channel(NULL, 0U, true));
    EXPECT((high_pins_b & LOW_SIDE_OUTPUT_1_Pin) != 0U);
    EXPECT(outputs.write_channel(NULL, 1U, false));
    EXPECT((high_pins_b & LOW_SIDE_OUTPUT_2_Pin) == 0U);
    EXPECT(!outputs.write_channel(NULL, 2U, true));

    EXPECT(outputs.set_driver_enabled(NULL, false));
    EXPECT((high_pins_b & OUTPUT_DRIVER_NENBL_Pin) != 0U);
    EXPECT(outputs.set_driver_enabled(NULL, true));
    EXPECT((high_pins_b & OUTPUT_DRIVER_NENBL_Pin) == 0U);
    EXPECT(outputs.read_driver_fault(NULL, &fault_active));
    EXPECT(!fault_active);
    high_pins_b &= (uint16_t)~OUTPUT_DRIVER_NFAULT_Pin;
    EXPECT(outputs.read_driver_fault(NULL, &fault_active));
    EXPECT(fault_active);

    ControllerHardwareProfile_WriteStatusIndicator(true);
    ControllerHardwareProfile_WriteFaultIndicator(true);
    EXPECT((high_pins_a & STATUS_LED_Pin) != 0U);
    EXPECT((high_pins_c & FAULT_LED_Pin) != 0U);
}

int main(void)
{
    TestIdentityConfigurationAndValidation();
    TestDigitalInputsAndService();
    TestDigitalOutputsAndIndicators();
    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)assertion_count,
        (unsigned long)failure_count
    );
    return failure_count == 0U ? 0 : 1;
}
