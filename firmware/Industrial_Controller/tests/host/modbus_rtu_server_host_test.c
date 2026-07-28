/**
 * @file modbus_rtu_server_host_test.c
 * @brief Host-unit coverage for the bounded Modbus RTU server core.
 */

#include "modbus_rtu_server.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_REQUEST_LENGTH  8U

static uint32_t host_assertion_count;
static uint32_t host_failure_count;
static uint32_t host_provider_call_count;
static ModbusRegisterReadResult host_provider_result;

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

static ModbusRegisterReadResult HostReadRegisters(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
)
{
    const uint16_t prefix = *(const uint16_t *)context;
    uint16_t index;

    host_provider_call_count++;

    if (host_provider_result != MODBUS_REGISTER_READ_OK)
    {
        return host_provider_result;
    }

    for (index = 0U; index < quantity; index++)
    {
        registers[index] =
            (uint16_t)(prefix + start_address + index);
    }

    return MODBUS_REGISTER_READ_OK;
}

static ModbusRtuServerConfiguration HostValidConfiguration(void)
{
    static uint16_t provider_prefix = 0x1000U;
    ModbusRtuServerConfiguration configuration = {
        .unit_address = 1U,
        .inter_character_timeout_us = 750U,
        .inter_frame_timeout_us = 1750U,
        .read_holding_registers = HostReadRegisters,
        .read_input_registers = HostReadRegisters,
        .register_context = &provider_prefix
    };

    return configuration;
}

static void HostResetServer(void)
{
    const ModbusRtuServerConfiguration configuration =
        HostValidConfiguration();

    host_provider_call_count = 0U;
    host_provider_result = MODBUS_REGISTER_READ_OK;
    HOST_EXPECT(ModbusRtuServer_Init(&configuration));
}

static void HostAppendCrc(uint8_t *frame, uint16_t payload_length)
{
    const uint16_t crc = ModbusRtuServer_CalculateCrc(
        frame,
        payload_length
    );

    frame[payload_length] = (uint8_t)(crc & 0x00FFU);
    frame[payload_length + 1U] = (uint8_t)(crc >> 8U);
}

static void HostBuildReadRequest(
    uint8_t *request,
    uint8_t address,
    uint8_t function,
    uint16_t start_address,
    uint16_t quantity
)
{
    request[0] = address;
    request[1] = function;
    request[2] = (uint8_t)(start_address >> 8U);
    request[3] = (uint8_t)(start_address & 0x00FFU);
    request[4] = (uint8_t)(quantity >> 8U);
    request[5] = (uint8_t)(quantity & 0x00FFU);
    HostAppendCrc(request, 6U);
}

static uint32_t HostFeedFrame(
    const uint8_t *frame,
    uint16_t length,
    uint32_t first_timestamp_us,
    uint32_t byte_spacing_us
)
{
    uint32_t timestamp_us = first_timestamp_us;
    uint16_t index;

    for (index = 0U; index < length; index++)
    {
        ModbusRtuServer_ReceiveByte(frame[index], timestamp_us);
        timestamp_us += byte_spacing_us;
    }

    return timestamp_us - byte_spacing_us;
}

static void HostCompleteFrame(
    const uint8_t *frame,
    uint16_t length,
    uint32_t first_timestamp_us
)
{
    const uint32_t last_timestamp_us = HostFeedFrame(
        frame,
        length,
        first_timestamp_us,
        100U
    );

    ModbusRtuServer_Process(last_timestamp_us + 1750U);
}

static void HostExpectValidResponseCrc(
    const uint8_t *response,
    uint16_t length
)
{
    const uint16_t received_crc =
        (uint16_t)response[length - 2U] |
        ((uint16_t)response[length - 1U] << 8U);

    HOST_EXPECT(length >= 4U);
    HOST_EXPECT(received_crc == ModbusRtuServer_CalculateCrc(
        response,
        (uint16_t)(length - 2U)
    ));
}

static void HostExpectException(
    const uint8_t *request,
    uint16_t request_length,
    uint8_t expected_function,
    uint8_t expected_exception
)
{
    const uint8_t *response = NULL;
    uint16_t response_length = 0U;

    HostCompleteFrame(request, request_length, 1000U);
    HOST_EXPECT(ModbusRtuServer_GetPendingResponse(
        &response,
        &response_length
    ));
    HOST_EXPECT(response_length == 5U);
    HOST_EXPECT(response[0] == 1U);
    HOST_EXPECT(response[1] == (uint8_t)(expected_function | 0x80U));
    HOST_EXPECT(response[2] == expected_exception);
    HostExpectValidResponseCrc(response, response_length);
}

static void HostTestInitialization(void)
{
    ModbusRtuServerConfiguration configuration =
        HostValidConfiguration();

    HOST_EXPECT(!ModbusRtuServer_Init(NULL));

    configuration.unit_address = 0U;
    HOST_EXPECT(!ModbusRtuServer_Init(&configuration));
    configuration.unit_address = 248U;
    HOST_EXPECT(!ModbusRtuServer_Init(&configuration));

    configuration = HostValidConfiguration();
    configuration.inter_character_timeout_us = 0U;
    HOST_EXPECT(!ModbusRtuServer_Init(&configuration));
    configuration.inter_character_timeout_us = 1750U;
    HOST_EXPECT(!ModbusRtuServer_Init(&configuration));

    configuration = HostValidConfiguration();
    configuration.read_holding_registers = NULL;
    HOST_EXPECT(!ModbusRtuServer_Init(&configuration));
    configuration = HostValidConfiguration();
    configuration.read_input_registers = NULL;
    HOST_EXPECT(!ModbusRtuServer_Init(&configuration));

    HostResetServer();
}

static void HostTestCrc(void)
{
    const uint8_t vector[] = {
        0x01U, 0x03U, 0x00U, 0x00U, 0x00U, 0x0AU
    };

    HOST_EXPECT(ModbusRtuServer_CalculateCrc(vector, sizeof(vector)) ==
                0xCDC5U);
    HOST_EXPECT(ModbusRtuServer_CalculateCrc(NULL, 0U) == 0xFFFFU);
    HOST_EXPECT(ModbusRtuServer_CalculateCrc(NULL, 1U) == 0U);
}

static void HostTestFrameTiming(void)
{
    uint8_t request[HOST_REQUEST_LENGTH];
    ModbusRtuServerSnapshot snapshot;
    uint32_t last_timestamp_us;

    HostResetServer();
    HostBuildReadRequest(request, 1U, 0x03U, 0U, 1U);
    last_timestamp_us = HostFeedFrame(request, sizeof(request), 100U, 100U);
    ModbusRtuServer_Process(last_timestamp_us + 1749U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.receive_state == MODBUS_RTU_RECEIVE_FRAME);
    HOST_EXPECT(snapshot.completed_frame_count == 0U);
    ModbusRtuServer_Process(last_timestamp_us + 1750U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.receive_state == MODBUS_RTU_RECEIVE_IDLE);
    HOST_EXPECT(snapshot.completed_frame_count == 1U);

    HostResetServer();
    ModbusRtuServer_ReceiveByte(request[0], 100U);
    ModbusRtuServer_ReceiveByte(request[1], 851U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.receive_state ==
                MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE);
    HOST_EXPECT(snapshot.gap_error_count == 1U);
    ModbusRtuServer_ReceiveByte(request[0], 2600U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.receive_state ==
                MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE);
    ModbusRtuServer_ReceiveByte(request[0], 4350U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.receive_state == MODBUS_RTU_RECEIVE_FRAME);
    HOST_EXPECT(snapshot.receive_length == 1U);

    HostResetServer();
    last_timestamp_us = HostFeedFrame(
        request,
        sizeof(request),
        UINT32_MAX - 400U,
        100U
    );
    ModbusRtuServer_Process(last_timestamp_us + 1750U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.completed_frame_count == 1U);
    HOST_EXPECT(snapshot.response_pending);
}

static void HostTestOverflow(void)
{
    ModbusRtuServerSnapshot snapshot;
    uint16_t index;

    HostResetServer();

    for (index = 0U; index < MODBUS_RTU_MAX_ADU_SIZE; index++)
    {
        ModbusRtuServer_ReceiveByte((uint8_t)index, index);
    }

    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.receive_length == MODBUS_RTU_MAX_ADU_SIZE);
    HOST_EXPECT(snapshot.overflow_count == 0U);
    ModbusRtuServer_ReceiveByte(0U, MODBUS_RTU_MAX_ADU_SIZE);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.receive_state ==
                MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE);
    HOST_EXPECT(snapshot.receive_length == 0U);
    HOST_EXPECT(snapshot.overflow_count == 1U);

    ModbusRtuServer_NotifyReceiveOverflow(1000U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.overflow_count == 2U);
}

static void HostTestFiltering(void)
{
    uint8_t request[HOST_REQUEST_LENGTH];
    ModbusRtuServerSnapshot snapshot;
    const uint8_t *response = NULL;
    uint16_t response_length = 0U;

    HostResetServer();
    HostBuildReadRequest(request, 1U, 0x03U, 0U, 1U);
    request[7] ^= 0x01U;
    HostCompleteFrame(request, sizeof(request), 0U);
    HOST_EXPECT(!ModbusRtuServer_GetPendingResponse(
        &response,
        &response_length
    ));
    HOST_EXPECT(host_provider_call_count == 0U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.crc_error_count == 1U);

    HostResetServer();
    HostBuildReadRequest(request, 2U, 0x03U, 0U, 1U);
    HostCompleteFrame(request, sizeof(request), 0U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.foreign_frame_count == 1U);
    HOST_EXPECT(host_provider_call_count == 0U);

    HostResetServer();
    HostBuildReadRequest(request, 0U, 0x03U, 0U, 1U);
    HostCompleteFrame(request, sizeof(request), 0U);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.broadcast_frame_count == 1U);
    HOST_EXPECT(host_provider_call_count == 0U);
}

static void HostTestReadResponses(void)
{
    uint8_t request[HOST_REQUEST_LENGTH];
    const uint8_t *response = NULL;
    uint16_t response_length = 0U;

    HostResetServer();
    HostBuildReadRequest(request, 1U, 0x03U, 2U, 1U);
    HostCompleteFrame(request, sizeof(request), 0U);
    HOST_EXPECT(ModbusRtuServer_GetPendingResponse(
        &response,
        &response_length
    ));
    HOST_EXPECT(response_length == 7U);
    HOST_EXPECT(response[0] == 1U);
    HOST_EXPECT(response[1] == 0x03U);
    HOST_EXPECT(response[2] == 2U);
    HOST_EXPECT(response[3] == 0x10U);
    HOST_EXPECT(response[4] == 0x02U);
    HostExpectValidResponseCrc(response, response_length);

    HostResetServer();
    HostBuildReadRequest(request, 1U, 0x04U, 0U, 125U);
    HostCompleteFrame(request, sizeof(request), 0U);
    HOST_EXPECT(ModbusRtuServer_GetPendingResponse(
        &response,
        &response_length
    ));
    HOST_EXPECT(response_length == 255U);
    HOST_EXPECT(response[1] == 0x04U);
    HOST_EXPECT(response[2] == 250U);
    HOST_EXPECT(response[3] == 0x10U);
    HOST_EXPECT(response[4] == 0x00U);
    HOST_EXPECT(response[251] == 0x10U);
    HOST_EXPECT(response[252] == 0x7CU);
    HostExpectValidResponseCrc(response, response_length);
}

static void HostTestExceptions(void)
{
    uint8_t request[HOST_REQUEST_LENGTH];
    uint8_t malformed_request[6] = {1U, 0x03U, 0U, 0U, 0U, 0U};

    HostResetServer();
    HostBuildReadRequest(request, 1U, 0x06U, 0U, 1U);
    HostExpectException(request, sizeof(request), 0x06U, 0x01U);

    HostResetServer();
    host_provider_result = MODBUS_REGISTER_READ_ILLEGAL_ADDRESS;
    HostBuildReadRequest(request, 1U, 0x03U, 0U, 1U);
    HostExpectException(request, sizeof(request), 0x03U, 0x02U);

    HostResetServer();
    HostBuildReadRequest(request, 1U, 0x04U, 0U, 0U);
    HostExpectException(request, sizeof(request), 0x04U, 0x03U);

    HostResetServer();
    HostBuildReadRequest(request, 1U, 0x03U, 0U, 126U);
    HostExpectException(request, sizeof(request), 0x03U, 0x03U);

    HostResetServer();
    HostAppendCrc(malformed_request, 4U);
    HostExpectException(
        malformed_request,
        sizeof(malformed_request),
        0x03U,
        0x03U
    );

    HostResetServer();
    host_provider_result = MODBUS_REGISTER_READ_SERVER_FAILURE;
    HostBuildReadRequest(request, 1U, 0x04U, 0U, 1U);
    HostExpectException(request, sizeof(request), 0x04U, 0x04U);
}

static void HostTestResponseRetention(void)
{
    uint8_t first_request[HOST_REQUEST_LENGTH];
    uint8_t second_request[HOST_REQUEST_LENGTH];
    uint8_t retained_response[7];
    const uint8_t *response = NULL;
    uint16_t response_length = 0U;
    ModbusRtuServerSnapshot snapshot;

    HostResetServer();
    HostBuildReadRequest(first_request, 1U, 0x03U, 0U, 1U);
    HostCompleteFrame(first_request, sizeof(first_request), 0U);
    HOST_EXPECT(ModbusRtuServer_GetPendingResponse(
        &response,
        &response_length
    ));
    HOST_EXPECT(response_length == sizeof(retained_response));
    (void)memcpy(retained_response, response, sizeof(retained_response));

    HostBuildReadRequest(second_request, 1U, 0x04U, 1U, 1U);
    HostCompleteFrame(second_request, sizeof(second_request), 5000U);
    HOST_EXPECT(ModbusRtuServer_GetPendingResponse(
        &response,
        &response_length
    ));
    HOST_EXPECT(memcmp(
        retained_response,
        response,
        sizeof(retained_response)
    ) == 0);
    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.busy_drop_count == 1U);
    HOST_EXPECT(host_provider_call_count == 1U);

    HOST_EXPECT(ModbusRtuServer_AcknowledgeResponse());
    HOST_EXPECT(!ModbusRtuServer_AcknowledgeResponse());
    HOST_EXPECT(!ModbusRtuServer_GetPendingResponse(
        &response,
        &response_length
    ));
}

static void HostTestCounterSaturation(void)
{
    uint8_t request[HOST_REQUEST_LENGTH];
    ModbusRtuServerSnapshot snapshot;
    uint8_t repeat;

    HostResetServer();

    for (repeat = 0U; repeat < 4U; repeat++)
    {
        HostBuildReadRequest(request, 2U, 0x03U, 0U, 1U);
        HostCompleteFrame(request, sizeof(request), repeat * 3000U);
    }

    HOST_EXPECT(ModbusRtuServer_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.received_byte_count == 2U);
    HOST_EXPECT(snapshot.completed_frame_count == 2U);
    HOST_EXPECT(snapshot.foreign_frame_count == 2U);
}

int main(void)
{
    HostTestInitialization();
    HostTestCrc();
    HostTestFrameTiming();
    HostTestOverflow();
    HostTestFiltering();
    HostTestReadResponses();
    HostTestExceptions();
    HostTestResponseRetention();
    HostTestCounterSaturation();

    (void)printf(
        "modbus_rtu_server_host_test assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
