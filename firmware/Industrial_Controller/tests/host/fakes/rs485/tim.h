/**
 * @file tim.h
 * @brief Minimal TIM2 HAL surface for RS-485 service host tests.
 */

#ifndef HOST_TEST_RS485_FAKE_TIM_H
#define HOST_TEST_RS485_FAKE_TIM_H

#include "main.h"

extern TIM_HandleTypeDef htim2;

HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *timer);

#define __HAL_TIM_GET_COUNTER(timer)  ((timer)->Instance->CNT)

#endif /* HOST_TEST_RS485_FAKE_TIM_H */
