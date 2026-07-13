#include "uart_console.h"

#include "usart.h"

#include <stddef.h>
#include <string.h>

bool UartConsole_Write(const char *text)
{
    if (text == NULL)
    {
        return false;
    }

    const size_t length = strlen(text);

    if (length > UINT16_MAX)
    {
        return false;
    }

    return HAL_UART_Transmit(
               &huart2,
               (const uint8_t *)text,
               (uint16_t)length,
               100U
           ) == HAL_OK;
}

bool UartConsole_TryReadByte(uint8_t *byte)
{
    if (byte == NULL)
    {
        return false;
    }

    return HAL_UART_Receive(
               &huart2,
               byte,
               1U,
               0U
           ) == HAL_OK;
}