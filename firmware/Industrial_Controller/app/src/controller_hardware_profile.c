/**
 * @file controller_hardware_profile.c
 * @brief Maps logical controller resources to static board symbols.
 */

#include "controller_hardware_profile.h"

#include "adc.h"
#include "can.h"
#include "main.h"
#include "tim.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CONTROLLER_INPUT_DEBOUNCE_MS       30U
#define CONTROLLER_ADC_MAX_RAW             4095U
#define CONTROLLER_ANALOG_CONFIRMATION_MS  100U
#define CONTROLLER_ANALOG_STALE_MS         100U
#define CONTROLLER_PWM_PERIOD              4199U

#if INDUSTRIAL_CUSTOM_BOARD
static bool ControllerHardwareProfile_AdcConfigurationIsValid(void)
{
    const DMA_HandleTypeDef *dma = hadc1.DMA_Handle;

    return
        (hadc1.Instance == ADC1) &&
        (hadc1.Init.ClockPrescaler == ADC_CLOCK_SYNC_PCLK_DIV4) &&
        (hadc1.Init.Resolution == ADC_RESOLUTION_12B) &&
        (hadc1.Init.ScanConvMode == ENABLE) &&
        (hadc1.Init.ContinuousConvMode == DISABLE) &&
        (hadc1.Init.DiscontinuousConvMode == DISABLE) &&
        (hadc1.Init.ExternalTrigConvEdge ==
            ADC_EXTERNALTRIGCONVEDGE_NONE) &&
        (hadc1.Init.ExternalTrigConv == ADC_SOFTWARE_START) &&
        (hadc1.Init.DataAlign == ADC_DATAALIGN_RIGHT) &&
        (hadc1.Init.NbrOfConversion == 2U) &&
        (hadc1.Init.DMAContinuousRequests == DISABLE) &&
        (hadc1.Init.EOCSelection == ADC_EOC_SEQ_CONV) &&
        (dma != NULL) &&
        (dma->Instance == DMA2_Stream0) &&
        (dma->Init.Channel == DMA_CHANNEL_0) &&
        (dma->Init.Direction == DMA_PERIPH_TO_MEMORY) &&
        (dma->Init.PeriphInc == DMA_PINC_DISABLE) &&
        (dma->Init.MemInc == DMA_MINC_ENABLE) &&
        (dma->Init.PeriphDataAlignment == DMA_PDATAALIGN_HALFWORD) &&
        (dma->Init.MemDataAlignment == DMA_MDATAALIGN_HALFWORD) &&
        (dma->Init.Mode == DMA_NORMAL) &&
        (dma->Init.Priority == DMA_PRIORITY_LOW) &&
        (dma->Init.FIFOMode == DMA_FIFOMODE_DISABLE) &&
        (dma->Init.MemBurst == DMA_MBURST_SINGLE) &&
        (dma->Init.PeriphBurst == DMA_PBURST_SINGLE);
}

static bool ControllerHardwareProfile_PwmTimerIsValid(
    const TIM_HandleTypeDef *timer,
    const TIM_TypeDef *instance
)
{
    return
        (timer->Instance == instance) &&
        (timer->Init.Prescaler == 0U) &&
        (timer->Init.CounterMode == TIM_COUNTERMODE_UP) &&
        (timer->Init.Period == CONTROLLER_PWM_PERIOD) &&
        (timer->Init.ClockDivision == TIM_CLOCKDIVISION_DIV1) &&
        (timer->Init.RepetitionCounter == 0U) &&
        (timer->Init.AutoReloadPreload ==
            TIM_AUTORELOAD_PRELOAD_ENABLE);
}

static bool ControllerHardwareProfile_CanConfigurationIsValid(void)
{
    return
        (hcan1.Instance == CAN1) &&
        (hcan1.Init.Prescaler == 6U) &&
        (hcan1.Init.Mode == CAN_MODE_NORMAL) &&
        (hcan1.Init.SyncJumpWidth == CAN_SJW_1TQ) &&
        (hcan1.Init.TimeSeg1 == CAN_BS1_11TQ) &&
        (hcan1.Init.TimeSeg2 == CAN_BS2_2TQ) &&
        (hcan1.Init.TimeTriggeredMode == DISABLE) &&
        (hcan1.Init.AutoBusOff == ENABLE) &&
        (hcan1.Init.AutoWakeUp == DISABLE) &&
        (hcan1.Init.AutoRetransmission == ENABLE) &&
        (hcan1.Init.ReceiveFifoLocked == DISABLE) &&
        (hcan1.Init.TransmitFifoPriority == DISABLE);
}
#endif

#if INDUSTRIAL_CUSTOM_BOARD

#ifndef INTERLOCK_INPUT_Pin
#error "Static board symbol INTERLOCK_INPUT must map to PC0"
#endif
#ifndef INTERLOCK_INPUT_GPIO_Port
#error "Static board symbol INTERLOCK_INPUT must map to PC0"
#endif
#ifndef DIGITAL_INPUT_2_Pin
#error "Static board symbol DIGITAL_INPUT_2 must map to PC1"
#endif
#ifndef DIGITAL_INPUT_2_GPIO_Port
#error "Static board symbol DIGITAL_INPUT_2 must map to PC1"
#endif
#ifndef DIGITAL_INPUT_3_Pin
#error "Static board symbol DIGITAL_INPUT_3 must map to PC2"
#endif
#ifndef DIGITAL_INPUT_3_GPIO_Port
#error "Static board symbol DIGITAL_INPUT_3 must map to PC2"
#endif
#ifndef DIGITAL_INPUT_4_Pin
#error "Static board symbol DIGITAL_INPUT_4 must map to PC3"
#endif
#ifndef DIGITAL_INPUT_4_GPIO_Port
#error "Static board symbol DIGITAL_INPUT_4 must map to PC3"
#endif
#ifndef SERVICE_INPUT_Pin
#error "Static board symbol SERVICE_INPUT must map to PC13"
#endif
#ifndef SERVICE_INPUT_GPIO_Port
#error "Static board symbol SERVICE_INPUT must map to PC13"
#endif
#ifndef OUTPUT_DRIVER_NFAULT_Pin
#error "Static board symbol OUTPUT_DRIVER_NFAULT must map to PB4"
#endif
#ifndef OUTPUT_DRIVER_NFAULT_GPIO_Port
#error "Static board symbol OUTPUT_DRIVER_NFAULT must map to PB4"
#endif
#ifndef OUTPUT_DRIVER_NENBL_Pin
#error "Static board symbol OUTPUT_DRIVER_NENBL must map to PB5"
#endif
#ifndef OUTPUT_DRIVER_NENBL_GPIO_Port
#error "Static board symbol OUTPUT_DRIVER_NENBL must map to PB5"
#endif
#ifndef LOW_SIDE_OUTPUT_1_Pin
#error "Static board symbol LOW_SIDE_OUTPUT_1 must map to PB6"
#endif
#ifndef LOW_SIDE_OUTPUT_1_GPIO_Port
#error "Static board symbol LOW_SIDE_OUTPUT_1 must map to PB6"
#endif
#ifndef LOW_SIDE_OUTPUT_2_Pin
#error "Static board symbol LOW_SIDE_OUTPUT_2 must map to PB7"
#endif
#ifndef LOW_SIDE_OUTPUT_2_GPIO_Port
#error "Static board symbol LOW_SIDE_OUTPUT_2 must map to PB7"
#endif
#ifndef STATUS_LED_Pin
#error "Static board symbol STATUS_LED must map to PA5"
#endif
#ifndef STATUS_LED_GPIO_Port
#error "Static board symbol STATUS_LED must map to PA5"
#endif
#ifndef FAULT_LED_Pin
#error "Static board symbol FAULT_LED must map to PC5"
#endif
#ifndef FAULT_LED_GPIO_Port
#error "Static board symbol FAULT_LED must map to PC5"
#endif
#ifndef FRAM_CS_Pin
#error "Static board symbol FRAM_CS must map to PA4"
#endif
#ifndef FRAM_CS_GPIO_Port
#error "Static board symbol FRAM_CS must map to PA4"
#endif
#ifndef NOR_CS_Pin
#error "Static board symbol NOR_CS must map to PC4"
#endif
#ifndef NOR_CS_GPIO_Port
#error "Static board symbol NOR_CS must map to PC4"
#endif
#ifndef RS485_DE_RE_Pin
#error "Static board symbol RS485_DE_RE must map to PC12"
#endif
#ifndef RS485_DE_RE_GPIO_Port
#error "Static board symbol RS485_DE_RE must map to PC12"
#endif

#else

#ifndef SAFETY_INPUT_Pin
#error "Static development-board symbol SAFETY_INPUT is missing"
#endif
#ifndef SAFETY_INPUT_GPIO_Port
#error "Static development-board symbol SAFETY_INPUT is missing"
#endif
#ifndef OUTPUT_ENABLE_Pin
#error "Static development-board symbol OUTPUT_ENABLE is missing"
#endif
#ifndef OUTPUT_ENABLE_GPIO_Port
#error "Static development-board symbol OUTPUT_ENABLE is missing"
#endif
#ifndef LD2_Pin
#error "Static development-board symbol LD2 is missing"
#endif
#ifndef LD2_GPIO_Port
#error "Static development-board symbol LD2 is missing"
#endif

#endif

_Static_assert(
    CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT <=
        DIGITAL_INPUT_BANK_MAX_CHANNELS,
    "Selected digital-input count exceeds bank capacity"
);

_Static_assert(
    CONTROLLER_HARDWARE_DIGITAL_OUTPUT_COUNT <=
        DIGITAL_OUTPUT_BANK_MAX_CHANNELS,
    "Selected digital-output count exceeds bank capacity"
);

_Static_assert(
    CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT <=
        ANALOG_INPUT_BANK_MAX_CHANNELS,
    "Selected analog-input count exceeds bank capacity"
);

static bool ControllerHardwareProfile_ReadDigitalInput(
    void *context,
    uint8_t channel,
    bool *level_high
)
{
    GPIO_TypeDef *port;
    uint16_t pin;

    (void)context;

    if ((level_high == NULL) ||
        (channel >= CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT))
    {
        return false;
    }

#if INDUSTRIAL_CUSTOM_BOARD
    switch (channel)
    {
        case 0U:
            port = INTERLOCK_INPUT_GPIO_Port;
            pin = INTERLOCK_INPUT_Pin;
            break;

        case 1U:
            port = DIGITAL_INPUT_2_GPIO_Port;
            pin = DIGITAL_INPUT_2_Pin;
            break;

        case 2U:
            port = DIGITAL_INPUT_3_GPIO_Port;
            pin = DIGITAL_INPUT_3_Pin;
            break;

        case 3U:
            port = DIGITAL_INPUT_4_GPIO_Port;
            pin = DIGITAL_INPUT_4_Pin;
            break;

        default:
            return false;
    }
#else
    if (channel != 0U)
    {
        return false;
    }

    port = SAFETY_INPUT_GPIO_Port;
    pin = SAFETY_INPUT_Pin;
#endif

    *level_high =
        HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_SET;
    return true;
}

static bool ControllerHardwareProfile_WriteDigitalOutput(
    void *context,
    uint8_t channel,
    bool active
)
{
    GPIO_TypeDef *port;
    uint16_t pin;

    (void)context;

#if INDUSTRIAL_CUSTOM_BOARD
    if (channel == 0U)
    {
        port = LOW_SIDE_OUTPUT_1_GPIO_Port;
        pin = LOW_SIDE_OUTPUT_1_Pin;
    }
    else if (channel == 1U)
    {
        port = LOW_SIDE_OUTPUT_2_GPIO_Port;
        pin = LOW_SIDE_OUTPUT_2_Pin;
    }
    else
    {
        return false;
    }
#else
    if (channel != 0U)
    {
        return false;
    }

    port = OUTPUT_ENABLE_GPIO_Port;
    pin = OUTPUT_ENABLE_Pin;
#endif

    HAL_GPIO_WritePin(
        port,
        pin,
        active ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
    return true;
}

#if INDUSTRIAL_CUSTOM_BOARD
static bool ControllerHardwareProfile_SetOutputDriverEnabled(
    void *context,
    bool enabled
)
{
    (void)context;

    HAL_GPIO_WritePin(
        OUTPUT_DRIVER_NENBL_GPIO_Port,
        OUTPUT_DRIVER_NENBL_Pin,
        enabled ? GPIO_PIN_RESET : GPIO_PIN_SET
    );
    return true;
}

static bool ControllerHardwareProfile_ReadOutputDriverFault(
    void *context,
    bool *fault_active
)
{
    (void)context;

    if (fault_active == NULL)
    {
        return false;
    }

    *fault_active =
        HAL_GPIO_ReadPin(
            OUTPUT_DRIVER_NFAULT_GPIO_Port,
            OUTPUT_DRIVER_NFAULT_Pin
        ) == GPIO_PIN_RESET;
    return true;
}
#endif

static bool ControllerHardwareProfile_PinMapIsValid(void)
{
#if INDUSTRIAL_CUSTOM_BOARD
    return
        (INTERLOCK_INPUT_GPIO_Port == GPIOC) &&
        (INTERLOCK_INPUT_Pin == GPIO_PIN_0) &&
        (DIGITAL_INPUT_2_GPIO_Port == GPIOC) &&
        (DIGITAL_INPUT_2_Pin == GPIO_PIN_1) &&
        (DIGITAL_INPUT_3_GPIO_Port == GPIOC) &&
        (DIGITAL_INPUT_3_Pin == GPIO_PIN_2) &&
        (DIGITAL_INPUT_4_GPIO_Port == GPIOC) &&
        (DIGITAL_INPUT_4_Pin == GPIO_PIN_3) &&
        (SERVICE_INPUT_GPIO_Port == GPIOC) &&
        (SERVICE_INPUT_Pin == GPIO_PIN_13) &&
        (OUTPUT_DRIVER_NFAULT_GPIO_Port == GPIOB) &&
        (OUTPUT_DRIVER_NFAULT_Pin == GPIO_PIN_4) &&
        (OUTPUT_DRIVER_NENBL_GPIO_Port == GPIOB) &&
        (OUTPUT_DRIVER_NENBL_Pin == GPIO_PIN_5) &&
        (LOW_SIDE_OUTPUT_1_GPIO_Port == GPIOB) &&
        (LOW_SIDE_OUTPUT_1_Pin == GPIO_PIN_6) &&
        (LOW_SIDE_OUTPUT_2_GPIO_Port == GPIOB) &&
        (LOW_SIDE_OUTPUT_2_Pin == GPIO_PIN_7) &&
        (STATUS_LED_GPIO_Port == GPIOA) &&
        (STATUS_LED_Pin == GPIO_PIN_5) &&
        (FAULT_LED_GPIO_Port == GPIOC) &&
        (FAULT_LED_Pin == GPIO_PIN_5) &&
        (FRAM_CS_GPIO_Port == GPIOA) &&
        (FRAM_CS_Pin == GPIO_PIN_4) &&
        (NOR_CS_GPIO_Port == GPIOC) &&
        (NOR_CS_Pin == GPIO_PIN_4) &&
        (RS485_DE_RE_GPIO_Port == GPIOC) &&
        (RS485_DE_RE_Pin == GPIO_PIN_12);
#else
    return
        (SAFETY_INPUT_GPIO_Port == GPIOC) &&
        (SAFETY_INPUT_Pin == GPIO_PIN_13) &&
        (OUTPUT_ENABLE_GPIO_Port == GPIOB) &&
        (OUTPUT_ENABLE_Pin == GPIO_PIN_5) &&
        (LD2_GPIO_Port == GPIOA) &&
        (LD2_Pin == GPIO_PIN_5);
#endif
}

const char *ControllerHardwareProfile_GetName(void)
{
#if INDUSTRIAL_CUSTOM_BOARD
    return "STM32F446VE_CUSTOM_PCB";
#else
    return "NUCLEO_F446RE_DEVELOPMENT";
#endif
}

bool ControllerHardwareProfile_IsCustomBoard(void)
{
    return INDUSTRIAL_CUSTOM_BOARD != 0;
}

bool ControllerHardwareProfile_ValidateGeneratedConfiguration(void)
{
    if (!ControllerHardwareProfile_PinMapIsValid() ||
        (hadc1.Instance != ADC1) ||
        (hcan1.Instance != CAN1) ||
        (hcan1.Init.Prescaler != 6U) ||
        (hcan1.Init.SyncJumpWidth != CAN_SJW_1TQ) ||
        (hcan1.Init.TimeSeg1 != CAN_BS1_11TQ) ||
        (hcan1.Init.TimeSeg2 != CAN_BS2_2TQ) ||
        (htim8.Instance != TIM8) ||
        (htim8.Init.Prescaler != 0U) ||
        (htim8.Init.Period != CONTROLLER_PWM_PERIOD))
    {
        return false;
    }

#if INDUSTRIAL_CUSTOM_BOARD
    if (!ControllerHardwareProfile_AdcConfigurationIsValid() ||
        !ControllerHardwareProfile_PwmTimerIsValid(&htim1, TIM1) ||
        !ControllerHardwareProfile_PwmTimerIsValid(&htim8, TIM8) ||
        !ControllerHardwareProfile_CanConfigurationIsValid())
    {
        return false;
    }
#else
    if ((hadc1.Init.ScanConvMode != DISABLE) ||
        (hadc1.Init.NbrOfConversion != 1U) ||
        (hcan1.Init.Mode != CAN_MODE_LOOPBACK))
    {
        return false;
    }
#endif

    return true;
}

bool ControllerHardwareProfile_GetDigitalInputConfiguration(
    DigitalInputBankConfiguration *configuration
)
{
    uint8_t channel;

    if (configuration == NULL)
    {
        return false;
    }

    (void)memset(configuration, 0, sizeof(*configuration));
    configuration->channel_count =
        CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT;
    configuration->read =
        ControllerHardwareProfile_ReadDigitalInput;

    for (channel = 0U;
         channel < configuration->channel_count;
         channel++)
    {
        configuration->channels[channel].polarity =
            channel == 0U ?
                DIGITAL_INPUT_ACTIVE_LOW :
                DIGITAL_INPUT_ACTIVE_HIGH;
        configuration->channels[channel].activation_debounce_ms =
            CONTROLLER_INPUT_DEBOUNCE_MS;
        configuration->channels[channel].deactivation_debounce_ms =
            CONTROLLER_INPUT_DEBOUNCE_MS;
    }

    return true;
}

bool ControllerHardwareProfile_GetDigitalOutputConfiguration(
    DigitalOutputBankConfiguration *configuration
)
{
    if (configuration == NULL)
    {
        return false;
    }

    (void)memset(configuration, 0, sizeof(*configuration));
    configuration->channel_count =
        CONTROLLER_HARDWARE_DIGITAL_OUTPUT_COUNT;
    configuration->write_channel =
        ControllerHardwareProfile_WriteDigitalOutput;

#if INDUSTRIAL_CUSTOM_BOARD
    configuration->set_driver_enabled =
        ControllerHardwareProfile_SetOutputDriverEnabled;
    configuration->read_driver_fault =
        ControllerHardwareProfile_ReadOutputDriverFault;
#endif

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

    (void)memset(configuration, 0, sizeof(*configuration));
    configuration->channel_count =
        CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT;

#if INDUSTRIAL_CUSTOM_BOARD
    configuration->channels[0] =
        (AnalogInputChannelConfiguration)
        {
            .unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
            .adc_max_raw = CONTROLLER_ADC_MAX_RAW,
            .gain_numerator = 13200U,
            .gain_denominator = CONTROLLER_ADC_MAX_RAW,
            .offset = 0,
            .normal_min = 0,
            .normal_max = 10500,
            .confirmation_ms = CONTROLLER_ANALOG_CONFIRMATION_MS,
            .stale_timeout_ms = CONTROLLER_ANALOG_STALE_MS
        };
    configuration->channels[1] =
        (AnalogInputChannelConfiguration)
        {
            .unit = ANALOG_INPUT_UNIT_MICROAMPS,
            .adc_max_raw = CONTROLLER_ADC_MAX_RAW,
            .gain_numerator = 27500U,
            .gain_denominator = CONTROLLER_ADC_MAX_RAW,
            .offset = 0,
            .normal_min = 3600,
            .normal_max = 21000,
            .confirmation_ms = CONTROLLER_ANALOG_CONFIRMATION_MS,
            .stale_timeout_ms = CONTROLLER_ANALOG_STALE_MS
        };
#else
    configuration->channels[0] =
        (AnalogInputChannelConfiguration)
        {
            .unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
            .adc_max_raw = CONTROLLER_ADC_MAX_RAW,
            .gain_numerator = 3300U,
            .gain_denominator = CONTROLLER_ADC_MAX_RAW,
            .offset = 0,
            .normal_min = 500,
            .normal_max = 2800,
            .confirmation_ms = CONTROLLER_ANALOG_CONFIRMATION_MS,
            .stale_timeout_ms = CONTROLLER_ANALOG_STALE_MS
        };
#endif

    return true;
}

bool ControllerHardwareProfile_UsesAutomaticOutputRequest(void)
{
    return INDUSTRIAL_CUSTOM_BOARD == 0;
}

bool ControllerHardwareProfile_HasServiceInput(void)
{
    return INDUSTRIAL_CUSTOM_BOARD != 0;
}

bool ControllerHardwareProfile_ReadServiceRequest(bool *asserted)
{
    if (asserted == NULL)
    {
        return false;
    }

#if INDUSTRIAL_CUSTOM_BOARD
    *asserted =
        HAL_GPIO_ReadPin(
            SERVICE_INPUT_GPIO_Port,
            SERVICE_INPUT_Pin
        ) == GPIO_PIN_RESET;
    return true;
#else
    *asserted = false;
    return false;
#endif
}

void ControllerHardwareProfile_WriteStatusIndicator(bool active)
{
#if INDUSTRIAL_CUSTOM_BOARD
    HAL_GPIO_WritePin(
        STATUS_LED_GPIO_Port,
        STATUS_LED_Pin,
        active ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
#else
    HAL_GPIO_WritePin(
        LD2_GPIO_Port,
        LD2_Pin,
        active ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
#endif
}

void ControllerHardwareProfile_WriteFaultIndicator(bool active)
{
#if INDUSTRIAL_CUSTOM_BOARD
    HAL_GPIO_WritePin(
        FAULT_LED_GPIO_Port,
        FAULT_LED_Pin,
        active ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
#else
    (void)active;
#endif
}
