#ifndef HOST_STORAGE_MAIN_H
#define HOST_STORAGE_MAIN_H

#include <stdint.h>

typedef struct
{
    uint32_t marker;
} GPIO_TypeDef;

typedef enum
{
    GPIO_PIN_RESET = 0,
    GPIO_PIN_SET
} GPIO_PinState;

typedef enum
{
    HAL_OK = 0,
    HAL_ERROR,
    HAL_BUSY,
    HAL_TIMEOUT
} HAL_StatusTypeDef;

typedef enum
{
    HAL_SPI_STATE_RESET = 0,
    HAL_SPI_STATE_READY,
    HAL_SPI_STATE_BUSY
} HAL_SPI_StateTypeDef;

typedef struct
{
    uint32_t Mode;
    uint32_t Direction;
    uint32_t DataSize;
    uint32_t CLKPolarity;
    uint32_t CLKPhase;
    uint32_t NSS;
    uint32_t BaudRatePrescaler;
    uint32_t FirstBit;
    uint32_t TIMode;
    uint32_t CRCCalculation;
    uint32_t CRCPolynomial;
} SPI_InitTypeDef;

typedef struct
{
    void *Instance;
    SPI_InitTypeDef Init;
} SPI_HandleTypeDef;

extern GPIO_TypeDef host_storage_gpio_a;
extern GPIO_TypeDef host_storage_gpio_c;
extern uint32_t host_storage_spi2_instance;

#define GPIO_PIN_4 ((uint16_t)0x0010U)

#define FRAM_CS_Pin GPIO_PIN_4
#define FRAM_CS_GPIO_Port (&host_storage_gpio_a)
#define NOR_CS_Pin GPIO_PIN_4
#define NOR_CS_GPIO_Port (&host_storage_gpio_c)

#define SPI2 ((void *)&host_storage_spi2_instance)

#define SPI_MODE_MASTER 0x0001U
#define SPI_DIRECTION_2LINES 0x0002U
#define SPI_DATASIZE_8BIT 0x0003U
#define SPI_POLARITY_LOW 0x0004U
#define SPI_PHASE_1EDGE 0x0005U
#define SPI_NSS_SOFT 0x0006U
#define SPI_BAUDRATEPRESCALER_8 0x0007U
#define SPI_FIRSTBIT_MSB 0x0008U
#define SPI_TIMODE_DISABLE 0x0009U
#define SPI_CRCCALCULATION_DISABLE 0x000AU

void HAL_GPIO_WritePin(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState state
);

HAL_SPI_StateTypeDef HAL_SPI_GetState(
    const SPI_HandleTypeDef *handle
);

HAL_StatusTypeDef HAL_SPI_Transmit(
    SPI_HandleTypeDef *handle,
    uint8_t *data,
    uint16_t length,
    uint32_t timeout_ms
);

HAL_StatusTypeDef HAL_SPI_Receive(
    SPI_HandleTypeDef *handle,
    uint8_t *data,
    uint16_t length,
    uint32_t timeout_ms
);

HAL_StatusTypeDef HAL_SPI_TransmitReceive(
    SPI_HandleTypeDef *handle,
    uint8_t *transmit_data,
    uint8_t *receive_data,
    uint16_t length,
    uint32_t timeout_ms
);

#endif /* HOST_STORAGE_MAIN_H */
