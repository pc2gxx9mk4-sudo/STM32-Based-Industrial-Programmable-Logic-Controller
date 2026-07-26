/**
 * @file main.h
 * @brief Minimal GPIO and tick surface for SafetyInput host tests.
 */

#ifndef HOST_TEST_FAKE_MAIN_H
#define HOST_TEST_FAKE_MAIN_H

#include <stdint.h>

typedef struct
{
    uint32_t unused;
} GPIO_TypeDef;

typedef enum
{
    GPIO_PIN_RESET = 0,
    GPIO_PIN_SET
} GPIO_PinState;

#define GPIO_PIN_13  ((uint16_t)0x2000U)
#define GPIO_PIN_0   ((uint16_t)0x0001U)
#define GPIO_PIN_1   ((uint16_t)0x0002U)
#define GPIO_PIN_2   ((uint16_t)0x0004U)
#define GPIO_PIN_3   ((uint16_t)0x0008U)
#define GPIO_PIN_4   ((uint16_t)0x0010U)
#define GPIO_PIN_5   ((uint16_t)0x0020U)
#define GPIO_PIN_6   ((uint16_t)0x0040U)
#define GPIO_PIN_7   ((uint16_t)0x0080U)
#define GPIO_PIN_12  ((uint16_t)0x1000U)

extern GPIO_TypeDef host_gpio_a;
extern GPIO_TypeDef host_gpio_c;
extern GPIO_TypeDef host_gpio_b;

#define GPIOA (&host_gpio_a)
#define GPIOB (&host_gpio_b)
#define GPIOC (&host_gpio_c)

#define SAFETY_INPUT_GPIO_Port  (&host_gpio_c)
#define SAFETY_INPUT_Pin        GPIO_PIN_13

#define OUTPUT_ENABLE_GPIO_Port (&host_gpio_b)
#define OUTPUT_ENABLE_Pin       GPIO_PIN_5

#define INTERLOCK_INPUT_GPIO_Port       (&host_gpio_c)
#define INTERLOCK_INPUT_Pin             GPIO_PIN_0
#define DIGITAL_INPUT_2_GPIO_Port       (&host_gpio_c)
#define DIGITAL_INPUT_2_Pin             GPIO_PIN_1
#define DIGITAL_INPUT_3_GPIO_Port       (&host_gpio_c)
#define DIGITAL_INPUT_3_Pin             GPIO_PIN_2
#define DIGITAL_INPUT_4_GPIO_Port       (&host_gpio_c)
#define DIGITAL_INPUT_4_Pin             GPIO_PIN_3
#define SERVICE_INPUT_GPIO_Port         (&host_gpio_c)
#define SERVICE_INPUT_Pin               GPIO_PIN_13
#define OUTPUT_DRIVER_NFAULT_GPIO_Port  (&host_gpio_b)
#define OUTPUT_DRIVER_NFAULT_Pin        GPIO_PIN_4
#define OUTPUT_DRIVER_NENBL_GPIO_Port   (&host_gpio_b)
#define OUTPUT_DRIVER_NENBL_Pin         GPIO_PIN_5
#define LOW_SIDE_OUTPUT_1_GPIO_Port     (&host_gpio_b)
#define LOW_SIDE_OUTPUT_1_Pin           GPIO_PIN_6
#define LOW_SIDE_OUTPUT_2_GPIO_Port     (&host_gpio_b)
#define LOW_SIDE_OUTPUT_2_Pin           GPIO_PIN_7
#define STATUS_LED_GPIO_Port            (&host_gpio_a)
#define STATUS_LED_Pin                  GPIO_PIN_5
#define FAULT_LED_GPIO_Port             (&host_gpio_c)
#define FAULT_LED_Pin                   GPIO_PIN_5
#define FRAM_CS_GPIO_Port               (&host_gpio_a)
#define FRAM_CS_Pin                     GPIO_PIN_4
#define NOR_CS_GPIO_Port                (&host_gpio_c)
#define NOR_CS_Pin                      GPIO_PIN_4
#define RS485_DE_RE_GPIO_Port           (&host_gpio_c)
#define RS485_DE_RE_Pin                 GPIO_PIN_12

uint32_t HAL_GetTick(void);

GPIO_PinState HAL_GPIO_ReadPin(
    GPIO_TypeDef *port,
    uint16_t pin
);

void HAL_GPIO_WritePin(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState state
);

#endif /* HOST_TEST_FAKE_MAIN_H */
