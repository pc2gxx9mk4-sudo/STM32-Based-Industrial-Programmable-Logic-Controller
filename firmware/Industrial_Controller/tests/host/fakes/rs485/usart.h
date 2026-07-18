/**
 * @file usart.h
 * @brief Minimal USART3 HAL surface for RS-485 service host tests.
 */

#ifndef HOST_TEST_RS485_FAKE_USART_H
#define HOST_TEST_RS485_FAKE_USART_H

#include "main.h"

extern UART_HandleTypeDef huart3;

HAL_StatusTypeDef HAL_UART_Receive_IT(
    UART_HandleTypeDef *uart,
    uint8_t *data,
    uint16_t length
);

HAL_StatusTypeDef HAL_UART_Transmit_IT(
    UART_HandleTypeDef *uart,
    const uint8_t *data,
    uint16_t length
);

HAL_StatusTypeDef HAL_UART_AbortReceive(UART_HandleTypeDef *uart);

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart);
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart);
void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart);

#endif /* HOST_TEST_RS485_FAKE_USART_H */
