/**
 * @file modbus_register_map.h
 * @brief Defines the stable read-only Modbus register map.
 */

#ifndef MODBUS_REGISTER_MAP_H
#define MODBUS_REGISTER_MAP_H

#include "modbus_rtu_server.h"

#include <stdint.h>

#define MODBUS_REGISTER_MAP_VERSION             0x0100U
#define MODBUS_REGISTER_MAP_UNIT_ADDRESS        1U
#define MODBUS_REGISTER_MAP_BAUD_RATE           38400U
#define MODBUS_REGISTER_MAP_T1_5_US             750U
#define MODBUS_REGISTER_MAP_T3_5_US             1750U

/**
 * @brief Reads the fixed communication-profile register range.
 */
ModbusRegisterReadResult ModbusRegisterMap_ReadHoldingRegisters(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
);

/**
 * @brief Reads one complete contiguous live-state register range.
 */
ModbusRegisterReadResult ModbusRegisterMap_ReadInputRegisters(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
);

#endif /* MODBUS_REGISTER_MAP_H */
