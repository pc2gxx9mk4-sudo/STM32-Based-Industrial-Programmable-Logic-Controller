/**
 * @file modbus_application.h
 * @brief Connects RS-485 transport to the read-only Modbus RTU server.
 */

#ifndef MODBUS_APPLICATION_H
#define MODBUS_APPLICATION_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Initializes the frozen RTU server and physical transport profile.
 *
 * Generated GPIO, TIM2, and USART3 initialization must already be complete.
 */
bool ModbusApplication_Init(void);

/** @brief Initializes Modbus with one validated startup unit address. */
bool ModbusApplication_InitWithUnitAddress(uint8_t unit_address);

/**
 * @brief Performs bounded receive, framing, response, and recovery work.
 */
void ModbusApplication_Process(void);

/**
 * @brief Reports whether both the protocol and transport initialized.
 */
bool ModbusApplication_IsInitialized(void);

#endif /* MODBUS_APPLICATION_H */
