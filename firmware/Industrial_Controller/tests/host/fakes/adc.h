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
    uint32_t unused;
} DMA_Stream_TypeDef;

typedef struct
{
    uint32_t Channel;
    uint32_t Direction;
    uint32_t PeriphInc;
    uint32_t MemInc;
    uint32_t PeriphDataAlignment;
    uint32_t MemDataAlignment;
    uint32_t Mode;
    uint32_t Priority;
    uint32_t FIFOMode;
    uint32_t FIFOThreshold;
    uint32_t MemBurst;
    uint32_t PeriphBurst;
} DMA_InitTypeDef;

typedef struct
{
    DMA_Stream_TypeDef *Instance;
    DMA_InitTypeDef Init;
    void *Parent;
} DMA_HandleTypeDef;

typedef struct
{
    uint32_t ClockPrescaler;
    uint32_t Resolution;
    uint32_t ScanConvMode;
    uint32_t ContinuousConvMode;
    uint32_t DiscontinuousConvMode;
    uint32_t ExternalTrigConvEdge;
    uint32_t ExternalTrigConv;
    uint32_t DataAlign;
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
extern DMA_Stream_TypeDef host_dma2_stream0_instance;
extern ADC_HandleTypeDef hadc1;

#define ADC1 (&host_adc1_instance)
#define DMA2_Stream0 (&host_dma2_stream0_instance)
#define ENABLE               1U
#define DISABLE              0U
#define ADC_EOC_SEQ_CONV     0U
#define ADC_EOC_SINGLE_CONV  1U
#define ADC_CLOCK_SYNC_PCLK_DIV4       4U
#define ADC_RESOLUTION_12B             12U
#define ADC_EXTERNALTRIGCONVEDGE_NONE  0U
#define ADC_SOFTWARE_START             0U
#define ADC_DATAALIGN_RIGHT            0U
#define DMA_CHANNEL_0                  0U
#define DMA_PERIPH_TO_MEMORY           0U
#define DMA_PINC_DISABLE               0U
#define DMA_MINC_ENABLE                1U
#define DMA_PDATAALIGN_HALFWORD        1U
#define DMA_MDATAALIGN_HALFWORD        1U
#define DMA_NORMAL                     0U
#define DMA_CIRCULAR                   1U
#define DMA_PRIORITY_LOW               0U
#define DMA_FIFOMODE_DISABLE           0U
#define DMA_FIFO_THRESHOLD_FULL        1U
#define DMA_MBURST_SINGLE              0U
#define DMA_PBURST_SINGLE              0U

HAL_StatusTypeDef HAL_ADC_Start_IT(ADC_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_ADC_Start_DMA(
    ADC_HandleTypeDef *handle,
    uint32_t *data,
    uint32_t length
);
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *handle);

#endif /* HOST_TEST_FAKE_ADC_H */
