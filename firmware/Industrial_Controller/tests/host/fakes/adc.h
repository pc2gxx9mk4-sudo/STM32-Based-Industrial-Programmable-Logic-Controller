/**
 * @file adc.h
 * @brief Minimal ADC HAL fake for AnalogMonitor host tests.
 */

#ifndef HOST_TEST_FAKE_ADC_H
#define HOST_TEST_FAKE_ADC_H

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
    uint32_t unused;
} ADC_TypeDef;

typedef struct
{
    void *Parent;
} DMA_HandleTypeDef;

typedef struct
{
    uint32_t ScanConvMode;
    uint32_t ContinuousConvMode;
    uint32_t NbrOfConversion;
    uint32_t DMAContinuousRequests;
    uint32_t EOCSelection;
} ADC_InitTypeDef;

typedef struct
{
    ADC_TypeDef *Instance;
    ADC_InitTypeDef Init;
    DMA_HandleTypeDef *DMA_Handle;
} ADC_HandleTypeDef;

extern ADC_TypeDef host_adc1_instance;
extern ADC_HandleTypeDef hadc1;

#define ADC1 (&host_adc1_instance)
#define ENABLE               1U
#define DISABLE              0U
#define ADC_EOC_SEQ_CONV     0U
#define ADC_EOC_SINGLE_CONV  1U

HAL_StatusTypeDef HAL_ADC_Start_IT(ADC_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_ADC_Start_DMA(
    ADC_HandleTypeDef *handle,
    uint32_t *data,
    uint32_t length
);
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *handle);

#endif /* HOST_TEST_FAKE_ADC_H */
