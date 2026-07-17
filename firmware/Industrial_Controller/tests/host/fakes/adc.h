/**
 * @file adc.h
 * @brief Minimal ADC HAL fake for AnalogMonitor host tests.
 */

#ifndef HOST_TEST_FAKE_ADC_H
#define HOST_TEST_FAKE_ADC_H

#include <stdint.h>

typedef enum
{
    HAL_OK = 0,
    HAL_ERROR = 1
} HAL_StatusTypeDef;

typedef struct
{
    uint32_t unused;
} ADC_TypeDef;

typedef struct
{
    ADC_TypeDef *Instance;
} ADC_HandleTypeDef;

extern ADC_TypeDef host_adc1_instance;
extern ADC_HandleTypeDef hadc1;

#define ADC1 (&host_adc1_instance)

HAL_StatusTypeDef HAL_ADC_Start_IT(ADC_HandleTypeDef *handle);
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *handle);

#endif /* HOST_TEST_FAKE_ADC_H */
