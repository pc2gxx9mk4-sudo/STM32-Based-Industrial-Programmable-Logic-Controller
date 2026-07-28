/**
 * @file modbus_application_host_test.c
 * @brief Host integration coverage for the Modbus transport/core bridge.
 */

#include "modbus_application.h"

#include "modbus_register_map.h"
#include "modbus_rtu_server.h"
#include "rs485_service.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bool host_service_init_result;
static bool host_queue_result;
static bool host_overflow_pending;
static uint32_t host_overflow_timestamp_us;
static uint32_t host_now_us;
static Rs485ReceiveEvent host_events[64];
static uint8_t host_event_head;
static uint8_t host_event_tail;
static uint8_t host_transmit_data[RS485_SERVICE_MAX_ADU_SIZE];
static uint16_t host_transmit_length;
static uint32_t host_service_process_count;
static uint32_t host_queue_attempt_count;
static uint32_t host_shutdown_count;
static uint32_t host_register_read_count;
static uint8_t host_configured_unit_address;

static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}

bool Rs485Service_Init(void)
{
    return host_service_init_result;
}

void Rs485Service_Process(void)
{
    host_service_process_count++;
}

bool Rs485Service_QueueTransmit(const uint8_t *data, uint16_t length)
{
    host_queue_attempt_count++;

    if (!host_queue_result ||
        (data == NULL) ||
        (length > sizeof(host_transmit_data)))
    {
        return false;
    }

    (void)memcpy(host_transmit_data, data, length);
    host_transmit_length = length;
    return true;
}

bool Rs485Service_TryReceive(Rs485ReceiveEvent *event)
{
    if ((event == NULL) || (host_event_tail == host_event_head))
    {
        return false;
    }

    *event = host_events[host_event_tail];
    host_event_tail++;
    return true;
}

bool Rs485Service_TakeReceiveOverflow(uint32_t *timestamp_us)
{
    if ((timestamp_us == NULL) || !host_overflow_pending)
    {
        return false;
    }

    *timestamp_us = host_overflow_timestamp_us;
    host_overflow_pending = false;
    return true;
}

uint32_t Rs485Service_GetTimeUs(void)
{
    return host_now_us;
}

void Rs485Service_Shutdown(void)
{
    host_shutdown_count++;
}

ModbusRegisterReadResult ModbusRegisterMap_ReadHoldingRegisters(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
)
{
    uint16_t index;

    (void)context;
    host_register_read_count++;

    for (index = 0U; index < quantity; index++)
    {
        registers[index] =
            (uint16_t)(0xA000U + start_address + index);
    }

    return MODBUS_REGISTER_READ_OK;
}

bool ModbusRegisterMap_ConfigureUnitAddress(uint8_t unit_address)
{
    if ((unit_address == 0U) || (unit_address > 247U))
    {
        return false;
    }

    host_configured_unit_address = unit_address;
    return true;
}

uint8_t ModbusRegisterMap_GetUnitAddress(void)
{
    return host_configured_unit_address;
}

ModbusRegisterReadResult ModbusRegisterMap_ReadInputRegisters(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
)
{
    return ModbusRegisterMap_ReadHoldingRegisters(
        context,
        start_address,
        quantity,
        registers
    );
}

static void HostReset(void)
{
    host_service_init_result = true;
    host_queue_result = true;
    host_overflow_pending = false;
    host_overflow_timestamp_us = 0U;
    host_now_us = 0U;
    (void)memset(host_events, 0, sizeof(host_events));
    host_event_head = 0U;
    host_event_tail = 0U;
    (void)memset(host_transmit_data, 0, sizeof(host_transmit_data));
    host_transmit_length = 0U;
    host_service_process_count = 0U;
    host_queue_attempt_count = 0U;
    host_shutdown_count = 0U;
    host_register_read_count = 0U;
    host_configured_unit_address = 1U;
}

static void HostAppendCrc(uint8_t *request)
{
    const uint16_t crc = ModbusRtuServer_CalculateCrc(request, 6U);

    request[6] = (uint8_t)(crc & 0x00FFU);
    request[7] = (uint8_t)(crc >> 8U);
}

static void HostBuildRequest(uint8_t *request)
{
    request[0] = 1U;
    request[1] = 0x03U;
    request[2] = 0U;
    request[3] = 2U;
    request[4] = 0U;
    request[5] = 1U;
    HostAppendCrc(request);
}

static void HostQueueRequestEvents(
    const uint8_t *request,
    uint32_t first_timestamp_us
)
{
    uint8_t index;

    for (index = 0U; index < 8U; index++)
    {
        host_events[host_event_head].byte = request[index];
        host_events[host_event_head].timestamp_us =
            first_timestamp_us + ((uint32_t)index * 100U);
        host_event_head++;
    }
}

static void HostTestInitialization(void)
{
    HostReset();
    host_service_init_result = false;
    HOST_EXPECT(!ModbusApplication_Init());
    HOST_EXPECT(!ModbusApplication_IsInitialized());
    ModbusApplication_Process();
    HOST_EXPECT(host_service_process_count == 0U);

    HostReset();
    HOST_EXPECT(ModbusApplication_Init());
    HOST_EXPECT(ModbusApplication_IsInitialized());
    HOST_EXPECT(host_shutdown_count == 0U);
}

static void HostTestEndToEndRead(void)
{
    uint8_t request[8];
    uint16_t response_crc;

    HostReset();
    HOST_EXPECT(ModbusApplication_Init());
    HostBuildRequest(request);
    HostQueueRequestEvents(request, 1000U);
    host_now_us = 3450U;
    ModbusApplication_Process();

    HOST_EXPECT(host_service_process_count == 1U);
    HOST_EXPECT(host_register_read_count == 1U);
    HOST_EXPECT(host_queue_attempt_count == 1U);
    HOST_EXPECT(host_transmit_length == 7U);
    HOST_EXPECT(host_transmit_data[0] == 1U);
    HOST_EXPECT(host_transmit_data[1] == 0x03U);
    HOST_EXPECT(host_transmit_data[2] == 2U);
    HOST_EXPECT(host_transmit_data[3] == 0xA0U);
    HOST_EXPECT(host_transmit_data[4] == 0x02U);
    response_crc = ModbusRtuServer_CalculateCrc(
        host_transmit_data,
        5U
    );
    HOST_EXPECT(host_transmit_data[5] ==
                (uint8_t)(response_crc & 0x00FFU));
    HOST_EXPECT(host_transmit_data[6] == (uint8_t)(response_crc >> 8U));
}

static void HostTestResponseRetention(void)
{
    uint8_t request[8];
    ModbusRtuServerSnapshot snapshot;

    HostReset();
    host_queue_result = false;
    HOST_EXPECT(ModbusApplication_Init());
    HostBuildRequest(request);
    HostQueueRequestEvents(request, 1000U);
    host_now_us = 3450U;
    ModbusApplication_Process();

    HOST_EXPECT(host_queue_attempt_count == 1U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.response_pending);

    host_queue_result = true;
    ModbusApplication_Process();
    HOST_EXPECT(host_queue_attempt_count == 2U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.response_pending);
    HOST_EXPECT(host_transmit_length == 7U);
}

static void HostTestOverflowOrdering(void)
{
    uint8_t request[8];
    ModbusRtuServerSnapshot snapshot;

    HostReset();
    HOST_EXPECT(ModbusApplication_Init());
    HostBuildRequest(request);
    host_events[0].byte = request[0];
    host_events[0].timestamp_us = 1000U;
    host_events[1].byte = request[1];
    host_events[1].timestamp_us = 1100U;
    host_event_head = 2U;
    host_overflow_pending = true;
    host_overflow_timestamp_us = 1200U;
    host_now_us = 2950U;
    ModbusApplication_Process();

    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.overflow_count == 1U);
    HOST_EXPECT(snapshot.receive_state == MODBUS_RTU_RECEIVE_IDLE);
    HOST_EXPECT(!snapshot.response_pending);
    HOST_EXPECT(host_register_read_count == 0U);
    HOST_EXPECT(host_queue_attempt_count == 0U);
}

static void HostTestRuntimeUnitAddress(void)
{
    uint8_t request[8];

    HostReset();
    HOST_EXPECT(ModbusApplication_InitWithUnitAddress(247U));
    HOST_EXPECT(host_configured_unit_address == 247U);
    HostBuildRequest(request);
    request[0] = 247U;
    HostAppendCrc(request);
    HostQueueRequestEvents(request, 1000U);
    host_now_us = 3450U;
    ModbusApplication_Process();
    HOST_EXPECT(host_register_read_count == 1U);
    HOST_EXPECT(host_transmit_length == 7U);
    HOST_EXPECT(host_transmit_data[0] == 247U);

    HostReset();
    HOST_EXPECT(ModbusApplication_InitWithUnitAddress(247U));
    HostBuildRequest(request);
    HostQueueRequestEvents(request, 1000U);
    host_now_us = 3450U;
    ModbusApplication_Process();
    HOST_EXPECT(host_register_read_count == 0U);
    HOST_EXPECT(host_queue_attempt_count == 0U);

    HostReset();
    HOST_EXPECT(!ModbusApplication_InitWithUnitAddress(0U));
    HOST_EXPECT(!ModbusApplication_InitWithUnitAddress(248U));
    HOST_EXPECT(!ModbusApplication_IsInitialized());
}

int main(void)
{
    HostTestInitialization();
    HostTestEndToEndRead();
    HostTestResponseRetention();
    HostTestOverflowOrdering();
    HostTestRuntimeUnitAddress();

    (void)printf(
        "modbus_application_host_test assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
