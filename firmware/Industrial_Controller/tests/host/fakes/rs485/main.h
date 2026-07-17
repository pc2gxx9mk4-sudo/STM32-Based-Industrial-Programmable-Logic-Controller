/**
 * @file main.h
 * @brief Minimal GPIO and HAL types for RS-485 service host tests.
 */

#ifndef HOST_TEST_RS485_FAKE_MAIN_H
#define HOST_TEST_RS485_FAKE_MAIN_H

#include <stdint.h>

typedef enum
{
    HAL_OK = 0,
    HAL_ERROR = 1,
    HAL_BUSY = 2
} HAL_StatusTypeDef;

typedef struct
{
    uint32_t unused;
} GPIO_TypeDef;

typedef enum
{
    GPIO_PIN_RESET = 0,
    GPIO_PIN_SET
} GPIO_PinState;

typedef struct
{
    uint32_t BaudRate;
    uint32_t WordLength;
    uint32_t StopBits;
    uint32_t Parity;
    uint32_t Mode;
    uint32_t HwFlowCtl;
    uint32_t OverSampling;
} UART_InitTypeDef;

typedef struct
{
    void *Instance;
    UART_InitTypeDef Init;
} UART_HandleTypeDef;

typedef struct
{
    uint32_t Prescaler;
    uint32_t CounterMode;
    uint32_t Period;
    uint32_t ClockDivision;
} TIM_Base_InitTypeDef;

typedef struct
{
    uint32_t CNT;
} TIM_TypeDef;

typedef struct
{
    TIM_TypeDef *Instance;
    TIM_Base_InitTypeDef Init;
} TIM_HandleTypeDef;

#define UART_WORDLENGTH_9B     9U
#define UART_STOPBITS_1        1U
#define UART_PARITY_EVEN       2U
#define UART_MODE_TX_RX        3U
#define UART_HWCONTROL_NONE    0U
#define UART_OVERSAMPLING_16   16U

#define TIM_COUNTERMODE_UP      0U
#define TIM_CLOCKDIVISION_DIV1  0U

#define GPIO_PIN_12  ((uint16_t)0x1000U)

extern GPIO_TypeDef host_gpio_c;

#define RS485_DE_RE_GPIO_Port  (&host_gpio_c)
#define RS485_DE_RE_Pin        GPIO_PIN_12

void HAL_GPIO_WritePin(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState state
);

uint32_t __get_PRIMASK(void);
void __disable_irq(void);
void __enable_irq(void);

#endif /* HOST_TEST_RS485_FAKE_MAIN_H */
