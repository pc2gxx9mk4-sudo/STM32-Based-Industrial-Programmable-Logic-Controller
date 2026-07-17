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
#define GPIO_PIN_5   ((uint16_t)0x0020U)

extern GPIO_TypeDef host_gpio_c;
extern GPIO_TypeDef host_gpio_b;

#define SAFETY_INPUT_GPIO_Port  (&host_gpio_c)
#define SAFETY_INPUT_Pin        GPIO_PIN_13

#define OUTPUT_ENABLE_GPIO_Port (&host_gpio_b)
#define OUTPUT_ENABLE_Pin       GPIO_PIN_5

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
