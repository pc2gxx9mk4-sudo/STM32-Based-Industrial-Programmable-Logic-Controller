/**
 * @file controller_hardware_profile.c
 * @brief Maps logical controller resources to CubeMX-generated board symbols.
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

#ifndef INTERLOCK_INPUT_Pin
#error "Configure INTERLOCK_INPUT on PC0 in STM32CubeMX"
#endif
#ifndef INTERLOCK_INPUT_GPIO_Port
#error "Configure INTERLOCK_INPUT on PC0 in STM32CubeMX"
#endif
#ifndef DIGITAL_INPUT_2_Pin
#error "Configure DIGITAL_INPUT_2 on PC1 in STM32CubeMX"
#endif
#ifndef DIGITAL_INPUT_2_GPIO_Port
#error "Configure DIGITAL_INPUT_2 on PC1 in STM32CubeMX"
#endif
#ifndef DIGITAL_INPUT_3_Pin
#error "Configure DIGITAL_INPUT_3 on PC2 in STM32CubeMX"
#endif
#ifndef DIGITAL_INPUT_3_GPIO_Port
#error "Configure DIGITAL_INPUT_3 on PC2 in STM32CubeMX"
#endif
#ifndef DIGITAL_INPUT_4_Pin
#error "Configure DIGITAL_INPUT_4 on PC3 in STM32CubeMX"
#endif
#ifndef DIGITAL_INPUT_4_GPIO_Port
#error "Configure DIGITAL_INPUT_4 on PC3 in STM32CubeMX"
#endif
#ifndef SERVICE_INPUT_Pin
#error "Configure SERVICE_INPUT on PC13 in STM32CubeMX"
#endif
#ifndef SERVICE_INPUT_GPIO_Port
#error "Configure SERVICE_INPUT on PC13 in STM32CubeMX"
#endif
#ifndef OUTPUT_DRIVER_NFAULT_Pin
#error "Configure OUTPUT_DRIVER_NFAULT on PB4 in STM32CubeMX"
#endif
#ifndef OUTPUT_DRIVER_NFAULT_GPIO_Port
#error "Configure OUTPUT_DRIVER_NFAULT on PB4 in STM32CubeMX"
#endif
#ifndef OUTPUT_DRIVER_NENBL_Pin
#error "Configure OUTPUT_DRIVER_NENBL on PB5 in STM32CubeMX"
#endif
#ifndef OUTPUT_DRIVER_NENBL_GPIO_Port
#error "Configure OUTPUT_DRIVER_NENBL on PB5 in STM32CubeMX"
#endif
#ifndef LOW_SIDE_OUTPUT_1_Pin
#error "Configure LOW_SIDE_OUTPUT_1 on PB6 in STM32CubeMX"
#endif
#ifndef LOW_SIDE_OUTPUT_1_GPIO_Port
#error "Configure LOW_SIDE_OUTPUT_1 on PB6 in STM32CubeMX"
#endif
#ifndef LOW_SIDE_OUTPUT_2_Pin
#error "Configure LOW_SIDE_OUTPUT_2 on PB7 in STM32CubeMX"
#endif
#ifndef LOW_SIDE_OUTPUT_2_GPIO_Port
#error "Configure LOW_SIDE_OUTPUT_2 on PB7 in STM32CubeMX"
#endif
#ifndef STATUS_LED_Pin
#error "Configure STATUS_LED on PA5 in STM32CubeMX"
#endif
#ifndef STATUS_LED_GPIO_Port
#error "Configure STATUS_LED on PA5 in STM32CubeMX"
#endif
#ifndef FAULT_LED_Pin
#error "Configure FAULT_LED on PC5 in STM32CubeMX"
#endif
#ifndef FAULT_LED_GPIO_Port
#error "Configure FAULT_LED on PC5 in STM32CubeMX"
#endif
#ifndef FRAM_CS_Pin
#error "Configure FRAM_CS on PA4 in STM32CubeMX"
#endif
#ifndef FRAM_CS_GPIO_Port
#error "Configure FRAM_CS on PA4 in STM32CubeMX"
#endif
#ifndef NOR_CS_Pin
#error "Configure NOR_CS on PC4 in STM32CubeMX"
#endif
#ifndef NOR_CS_GPIO_Port
#error "Configure NOR_CS on PC4 in STM32CubeMX"
#endif
#ifndef RS485_DE_RE_Pin
#error "Configure RS485_DE_RE on PC12 in STM32CubeMX"
#endif
#ifndef RS485_DE_RE_GPIO_Port
#error "Configure RS485_DE_RE on PC12 in STM32CubeMX"
#endif

#else

#ifndef SAFETY_INPUT_Pin
#error "Configure SAFETY_INPUT in STM32CubeMX"
#endif
#ifndef SAFETY_INPUT_GPIO_Port
#error "Configure SAFETY_INPUT in STM32CubeMX"
#endif
#ifndef OUTPUT_ENABLE_Pin
#error "Configure OUTPUT_ENABLE in STM32CubeMX"
#endif
#ifndef OUTPUT_ENABLE_GPIO_Port
#error "Configure OUTPUT_ENABLE in STM32CubeMX"
#endif
#ifndef LD2_Pin
#error "Configure LD2 in STM32CubeMX"
#endif
#ifndef LD2_GPIO_Port
#error "Configure LD2 in STM32CubeMX"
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
    if ((hadc1.Init.ScanConvMode != ENABLE) ||
        (hadc1.Init.NbrOfConversion != 2U) ||
        (hadc1.Init.ContinuousConvMode != DISABLE) ||
        (hadc1.Init.DMAContinuousRequests != DISABLE) ||
        (hadc1.Init.EOCSelection != ADC_EOC_SEQ_CONV) ||
        (hadc1.DMA_Handle == NULL) ||
        (htim1.Instance != TIM1) ||
        (htim1.Init.Prescaler != 0U) ||
        (htim1.Init.Period != CONTROLLER_PWM_PERIOD) ||
        (hcan1.Init.Mode != CAN_MODE_NORMAL) ||
        (hcan1.Init.AutoBusOff != ENABLE) ||
        (hcan1.Init.AutoRetransmission != ENABLE))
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
