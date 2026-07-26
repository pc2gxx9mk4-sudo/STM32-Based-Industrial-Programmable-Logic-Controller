/**
  ******************************************************************************
  * @file    dma.c
  * @brief   DMA interrupt and clock initialization for ADC1.
  ******************************************************************************
  */

#include "dma.h"

DMA_HandleTypeDef hdma_adc1;

void MX_DMA_Init(void)
{
  __HAL_RCC_DMA2_CLK_ENABLE();

  HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);
}
