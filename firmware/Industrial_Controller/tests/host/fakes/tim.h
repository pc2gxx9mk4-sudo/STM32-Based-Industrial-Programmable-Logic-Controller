/**
 * @file tim.h
 * @brief Minimal host fake for the timer HAL used by PwmControl.
 */

#ifndef HOST_TEST_FAKE_TIM_H
#define HOST_TEST_FAKE_TIM_H

#include <stdint.h>

#ifndef HOST_TEST_HAL_STATUS_TYPE_DEFINED
#define HOST_TEST_HAL_STATUS_TYPE_DEFINED
typedef enum
{
    HAL_OK = 0,
    HAL_ERROR = 1
} HAL_StatusTypeDef;
#endif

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
    uint32_t Prescaler;
    uint32_t CounterMode;
    uint32_t Period;
    uint32_t ClockDivision;
    uint32_t RepetitionCounter;
    uint32_t AutoReloadPreload;
} TIM_Base_InitTypeDef;

typedef struct
{
    TIM_TypeDef *Instance;
    TIM_Base_InitTypeDef Init;
} TIM_HandleTypeDef;

#define TIM_CHANNEL_1  0U
#define TIM_CHANNEL_2  4U
#define TIM_CHANNEL_3  8U
#define TIM_CHANNEL_4  12U
#define TIM_COUNTERMODE_UP              0U
#define TIM_CLOCKDIVISION_DIV1          0U
#define TIM_AUTORELOAD_PRELOAD_DISABLE  0U
#define TIM_AUTORELOAD_PRELOAD_ENABLE   1U

extern TIM_HandleTypeDef htim8;
extern TIM_HandleTypeDef htim1;
extern TIM_TypeDef host_tim8_instance;
extern TIM_TypeDef host_tim1_instance;

#define TIM8 (&host_tim8_instance)
#define TIM1 (&host_tim1_instance)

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
