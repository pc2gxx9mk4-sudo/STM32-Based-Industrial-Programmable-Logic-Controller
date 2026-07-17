/**
 * @file stm32f4xx_hal.h
 * @brief Minimal HAL surface used by host-tested cooperative modules.
 */

#ifndef HOST_TEST_FAKE_STM32F4XX_HAL_H
#define HOST_TEST_FAKE_STM32F4XX_HAL_H

#include <stdint.h>

uint32_t HAL_GetTick(void);

#endif /* HOST_TEST_FAKE_STM32F4XX_HAL_H */
