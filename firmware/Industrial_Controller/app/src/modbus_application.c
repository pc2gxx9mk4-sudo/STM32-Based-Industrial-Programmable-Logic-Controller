/**
 * @file modbus_application.c
 * @brief Implements the bounded read-only Modbus application bridge.
 */

#include "modbus_application.h"

#include "modbus_register_map.h"
#include "modbus_rtu_server.h"
#include "rs485_service.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool modbus_application_initialized;

bool ModbusApplication_InitWithUnitAddress(uint8_t unit_address)
{
    const ModbusRtuServerConfiguration configuration = {
        .unit_address = unit_address,
        .inter_character_timeout_us = MODBUS_REGISTER_MAP_T1_5_US,
        .inter_frame_timeout_us = MODBUS_REGISTER_MAP_T3_5_US,
        .read_holding_registers =
            ModbusRegisterMap_ReadHoldingRegisters,
        .read_input_registers =
            ModbusRegisterMap_ReadInputRegisters,
        .register_context = NULL
    };

    modbus_application_initialized = false;

    if (!ModbusRegisterMap_ConfigureUnitAddress(unit_address))
    {
        return false;
    }

    if (!Rs485Service_Init())
    {
        return false;
    }

    if (!ModbusRtuServer_Init(&configuration))
    {
        Rs485Service_Shutdown();
        return false;
    }

    modbus_application_initialized = true;
    return true;
}

bool ModbusApplication_Init(void)
{
    return ModbusApplication_InitWithUnitAddress(
        MODBUS_REGISTER_MAP_UNIT_ADDRESS
    );
}

void ModbusApplication_Process(void)
{
    Rs485ReceiveEvent event;
    const uint8_t *response;
    uint16_t response_length;
    uint32_t overflow_timestamp_us;
    uint8_t event_count = 0U;

    if (!modbus_application_initialized)
    {
        return;
    }

    Rs485Service_Process();

    while ((event_count < RS485_SERVICE_RX_EVENT_CAPACITY) &&
           Rs485Service_TryReceive(&event))
    {
        ModbusRtuServer_ReceiveByte(event.byte, event.timestamp_us);
        event_count++;
    }

    if (Rs485Service_TakeReceiveOverflow(&overflow_timestamp_us))
    {
        ModbusRtuServer_NotifyReceiveOverflow(overflow_timestamp_us);
    }

    ModbusRtuServer_Process(Rs485Service_GetTimeUs());

    if (ModbusRtuServer_GetPendingResponse(
            &response,
            &response_length) &&
        Rs485Service_QueueTransmit(response, response_length))
    {
        (void)ModbusRtuServer_AcknowledgeResponse();
    }
}

bool ModbusApplication_IsInitialized(void)
{
    return modbus_application_initialized;
}
