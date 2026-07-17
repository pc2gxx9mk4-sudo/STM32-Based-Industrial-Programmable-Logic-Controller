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

extern GPIO_TypeDef host_gpio_c;

#define SAFETY_INPUT_GPIO_Port  (&host_gpio_c)
#define SAFETY_INPUT_Pin        GPIO_PIN_13

uint32_t HAL_GetTick(void);

GPIO_PinState HAL_GPIO_ReadPin(
    GPIO_TypeDef *port,
    uint16_t pin
);

#endif /* HOST_TEST_FAKE_MAIN_H */
