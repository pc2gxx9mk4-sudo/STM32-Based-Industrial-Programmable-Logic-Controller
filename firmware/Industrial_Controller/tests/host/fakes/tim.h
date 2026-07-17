/**
 * @file tim.h
 * @brief Minimal host fake for the timer HAL used by PwmControl.
 */

#ifndef HOST_TEST_FAKE_TIM_H
#define HOST_TEST_FAKE_TIM_H

#include <stdint.h>

typedef enum
{
    HAL_OK = 0,
    HAL_ERROR = 1
} HAL_StatusTypeDef;

typedef struct
{
    uint32_t ARR;
    uint32_t CCR1;
    uint32_t CCR2;
    uint32_t CCR3;
    uint32_t CCR4;
} TIM_TypeDef;

typedef struct
{
    TIM_TypeDef *Instance;
} TIM_HandleTypeDef;

#define TIM_CHANNEL_1  0U
#define TIM_CHANNEL_2  4U
#define TIM_CHANNEL_3  8U
#define TIM_CHANNEL_4  12U

extern TIM_HandleTypeDef htim8;

uint32_t HAL_GetTick(void);

HAL_StatusTypeDef HAL_TIM_PWM_Start(
    TIM_HandleTypeDef *timer,
    uint32_t channel
);

HAL_StatusTypeDef HAL_TIM_PWM_Stop(
    TIM_HandleTypeDef *timer,
    uint32_t channel
);

void HostTimer_SetCompare(
    TIM_HandleTypeDef *timer,
    uint32_t channel,
    uint32_t compare
);

#define __HAL_TIM_GET_AUTORELOAD(timer)  ((timer)->Instance->ARR)

#define __HAL_TIM_SET_COMPARE(timer, channel, compare) \
    HostTimer_SetCompare((timer), (channel), (compare))

#endif /* HOST_TEST_FAKE_TIM_H */
