#ifndef UART_CONSOLE_H
#define UART_CONSOLE_H

#include <stdbool.h>
#include <stdint.h>

bool UartConsole_Write(const char *text);
bool UartConsole_TryReadByte(uint8_t *byte);

#endif