/**
  ******************************************************************************
  * @file    dma.h
  * @brief   DMA resource declarations for the custom controller profile.
  ******************************************************************************
  */

#ifndef __DMA_H__
#define __DMA_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

extern DMA_HandleTypeDef hdma_adc1;

void MX_DMA_Init(void);

#ifdef __cplusplus
}
#endif

#endif /* __DMA_H__ */
