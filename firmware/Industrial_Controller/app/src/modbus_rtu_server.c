/**
 * @file modbus_rtu_server.c
 * @brief Implements bounded Modbus RTU framing and read dispatch.
 */

#include "modbus_rtu_server.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MODBUS_FUNCTION_READ_HOLDING_REGISTERS  0x03U
#define MODBUS_FUNCTION_READ_INPUT_REGISTERS    0x04U

#define MODBUS_EXCEPTION_ILLEGAL_FUNCTION       0x01U
#define MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS   0x02U
#define MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE     0x03U
#define MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE  0x04U

#define MODBUS_READ_REQUEST_LENGTH              8U
#define MODBUS_EXCEPTION_RESPONSE_LENGTH        5U

#ifdef MODBUS_RTU_TEST_COUNTER_MAX
#define MODBUS_RTU_COUNTER_MAX MODBUS_RTU_TEST_COUNTER_MAX
#else
#define MODBUS_RTU_COUNTER_MAX UINT32_MAX
#endif

static ModbusRtuServerConfiguration server_configuration;
static ModbusRtuServerSnapshot server_snapshot;
static uint8_t receive_buffer[MODBUS_RTU_MAX_ADU_SIZE];
static uint8_t response_buffer[MODBUS_RTU_MAX_ADU_SIZE];
static uint16_t register_scratch[MODBUS_RTU_MAX_READ_REGISTERS];
static uint32_t last_byte_timestamp_us;

_Static_assert(
    MODBUS_RTU_MAX_ADU_SIZE <= UINT16_MAX,
    "Modbus ADU size must fit in uint16_t"
);

_Static_assert(
    ((3U + (2U * MODBUS_RTU_MAX_READ_REGISTERS) + 2U) <=
     MODBUS_RTU_MAX_ADU_SIZE),
    "Maximum Modbus read response must fit in one ADU"
);

static void ModbusRtuServer_IncrementCounter(uint32_t *counter)
{
    if ((counter != NULL) && (*counter < MODBUS_RTU_COUNTER_MAX))
    {
        (*counter)++;
    }
}

uint16_t ModbusRtuServer_CalculateCrc(
    const uint8_t *data,
    uint16_t length
)
{
    uint16_t crc = 0xFFFFU;
    uint16_t index;

    if ((data == NULL) && (length > 0U))
    {
        return 0U;
    }

    for (index = 0U; index < length; index++)
    {
        uint8_t bit;

        crc ^= data[index];

        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x0001U) != 0U)
            {
                crc = (uint16_t)((crc >> 1U) ^ 0xA001U);
            }
            else
            {
                crc >>= 1U;
            }
        }
    }

    return crc;
}

static void ModbusRtuServer_AppendResponseCrc(uint16_t payload_length)
{
    const uint16_t crc = ModbusRtuServer_CalculateCrc(
        response_buffer,
        payload_length
    );

    response_buffer[payload_length] = (uint8_t)(crc & 0x00FFU);
    response_buffer[payload_length + 1U] = (uint8_t)(crc >> 8U);
    server_snapshot.response_length = payload_length + 2U;
    server_snapshot.response_pending = true;
    ModbusRtuServer_IncrementCounter(&server_snapshot.response_count);
}

static void ModbusRtuServer_BuildException(
    uint8_t function,
    uint8_t exception
)
{
    response_buffer[0] = server_configuration.unit_address;
    response_buffer[1] = function | 0x80U;
    response_buffer[2] = exception;
    ModbusRtuServer_AppendResponseCrc(
        MODBUS_EXCEPTION_RESPONSE_LENGTH - 2U
    );
    ModbusRtuServer_IncrementCounter(
        &server_snapshot.exception_response_count
    );
}

static bool ModbusRtuServer_IsFrameCrcValid(void)
{
    const uint16_t length = server_snapshot.receive_length;
    uint16_t received_crc;

    if (length < 4U)
    {
        return false;
    }

    received_crc =
        (uint16_t)receive_buffer[length - 2U] |
        ((uint16_t)receive_buffer[length - 1U] << 8U);

    return received_crc == ModbusRtuServer_CalculateCrc(
        receive_buffer,
        length - 2U
    );
}

static void ModbusRtuServer_HandleReadRequest(uint8_t function)
{
    ModbusRegisterReadCallback read_callback;
    ModbusRegisterReadResult read_result;
    uint16_t start_address;
    uint16_t quantity;
    uint16_t index;

    if (server_snapshot.receive_length != MODBUS_READ_REQUEST_LENGTH)
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.length_error_count
        );
        ModbusRtuServer_BuildException(
            function,
            MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE
        );
        return;
    }

    start_address =
        ((uint16_t)receive_buffer[2] << 8U) |
        (uint16_t)receive_buffer[3];
    quantity =
        ((uint16_t)receive_buffer[4] << 8U) |
        (uint16_t)receive_buffer[5];

    if ((quantity == 0U) ||
        (quantity > MODBUS_RTU_MAX_READ_REGISTERS))
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.invalid_value_count
        );
        ModbusRtuServer_BuildException(
            function,
            MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE
        );
        return;
    }

    read_callback =
        function == MODBUS_FUNCTION_READ_HOLDING_REGISTERS ?
            server_configuration.read_holding_registers :
            server_configuration.read_input_registers;

    read_result = read_callback(
        server_configuration.register_context,
        start_address,
        quantity,
        register_scratch
    );

    if (read_result == MODBUS_REGISTER_READ_ILLEGAL_ADDRESS)
    {
        ModbusRtuServer_BuildException(
            function,
            MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS
        );
        return;
    }

    if (read_result != MODBUS_REGISTER_READ_OK)
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.register_failure_count
        );
        ModbusRtuServer_BuildException(
            function,
            MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE
        );
        return;
    }

    response_buffer[0] = server_configuration.unit_address;
    response_buffer[1] = function;
    response_buffer[2] = (uint8_t)(quantity * 2U);

    for (index = 0U; index < quantity; index++)
    {
        response_buffer[3U + (2U * index)] =
            (uint8_t)(register_scratch[index] >> 8U);
        response_buffer[4U + (2U * index)] =
            (uint8_t)(register_scratch[index] & 0x00FFU);
    }

    ModbusRtuServer_AppendResponseCrc(
        (uint16_t)(3U + (2U * quantity))
    );
}

static void ModbusRtuServer_FinalizeFrame(void)
{
    uint8_t address;
    uint8_t function;

    ModbusRtuServer_IncrementCounter(
        &server_snapshot.completed_frame_count
    );

    if (server_snapshot.receive_length < 4U)
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.length_error_count
        );
        return;
    }

    if (!ModbusRtuServer_IsFrameCrcValid())
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.crc_error_count
        );
        return;
    }

    address = receive_buffer[0];

    if (address == 0U)
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.broadcast_frame_count
        );
        return;
    }

    if (address != server_configuration.unit_address)
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.foreign_frame_count
        );
        return;
    }

    ModbusRtuServer_IncrementCounter(
        &server_snapshot.addressed_frame_count
    );

    if (server_snapshot.response_pending)
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.busy_drop_count
        );
        return;
    }

    function = receive_buffer[1];

    if ((function == MODBUS_FUNCTION_READ_HOLDING_REGISTERS) ||
        (function == MODBUS_FUNCTION_READ_INPUT_REGISTERS))
    {
        ModbusRtuServer_HandleReadRequest(function);
        return;
    }

    ModbusRtuServer_BuildException(
        function,
        MODBUS_EXCEPTION_ILLEGAL_FUNCTION
    );
}

bool ModbusRtuServer_Init(
    const ModbusRtuServerConfiguration *configuration
)
{
    (void)memset(&server_configuration, 0, sizeof(server_configuration));
    (void)memset(&server_snapshot, 0, sizeof(server_snapshot));
    (void)memset(receive_buffer, 0, sizeof(receive_buffer));
    (void)memset(response_buffer, 0, sizeof(response_buffer));
    (void)memset(register_scratch, 0, sizeof(register_scratch));
    last_byte_timestamp_us = 0U;

    if ((configuration == NULL) ||
        (configuration->unit_address == 0U) ||
        (configuration->unit_address > 247U) ||
        (configuration->inter_character_timeout_us == 0U) ||
        (configuration->inter_frame_timeout_us <=
         configuration->inter_character_timeout_us) ||
        (configuration->read_holding_registers == NULL) ||
        (configuration->read_input_registers == NULL))
    {
        return false;
    }

    server_configuration = *configuration;
    server_snapshot.ready = true;
    server_snapshot.unit_address = configuration->unit_address;
    server_snapshot.receive_state = MODBUS_RTU_RECEIVE_IDLE;
    return true;
}

void ModbusRtuServer_ReceiveByte(
    uint8_t byte,
    uint32_t timestamp_us
)
{
    uint32_t gap_us = 0U;

    if (!server_snapshot.ready)
    {
        return;
    }

    ModbusRtuServer_IncrementCounter(
        &server_snapshot.received_byte_count
    );

    if (server_snapshot.response_pending &&
        (server_snapshot.receive_state == MODBUS_RTU_RECEIVE_IDLE))
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.busy_drop_count
        );
        server_snapshot.receive_state =
            MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE;
        last_byte_timestamp_us = timestamp_us;
        return;
    }

    if (server_snapshot.receive_state != MODBUS_RTU_RECEIVE_IDLE)
    {
        gap_us = (uint32_t)(timestamp_us - last_byte_timestamp_us);
    }

    if (server_snapshot.receive_state ==
        MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE)
    {
        if (gap_us < server_configuration.inter_frame_timeout_us)
        {
            last_byte_timestamp_us = timestamp_us;
            return;
        }

        server_snapshot.receive_state = MODBUS_RTU_RECEIVE_IDLE;
    }

    if (server_snapshot.receive_state == MODBUS_RTU_RECEIVE_FRAME)
    {
        if (gap_us >= server_configuration.inter_frame_timeout_us)
        {
            ModbusRtuServer_FinalizeFrame();
            server_snapshot.receive_length = 0U;
            server_snapshot.receive_state = MODBUS_RTU_RECEIVE_IDLE;

            if (server_snapshot.response_pending)
            {
                ModbusRtuServer_IncrementCounter(
                    &server_snapshot.busy_drop_count
                );
                server_snapshot.receive_state =
                    MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE;
                last_byte_timestamp_us = timestamp_us;
                return;
            }
        }
        else if (gap_us >
                 server_configuration.inter_character_timeout_us)
        {
            ModbusRtuServer_IncrementCounter(
                &server_snapshot.gap_error_count
            );
            server_snapshot.receive_length = 0U;
            server_snapshot.receive_state =
                MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE;
            last_byte_timestamp_us = timestamp_us;
            return;
        }
    }

    if (server_snapshot.receive_length >= MODBUS_RTU_MAX_ADU_SIZE)
    {
        ModbusRtuServer_IncrementCounter(
            &server_snapshot.overflow_count
        );
        server_snapshot.receive_length = 0U;
        server_snapshot.receive_state =
            MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE;
        last_byte_timestamp_us = timestamp_us;
        return;
    }

    receive_buffer[server_snapshot.receive_length] = byte;
    server_snapshot.receive_length++;
    server_snapshot.receive_state = MODBUS_RTU_RECEIVE_FRAME;
    last_byte_timestamp_us = timestamp_us;
}

void ModbusRtuServer_NotifyReceiveOverflow(uint32_t timestamp_us)
{
    if (!server_snapshot.ready)
    {
        return;
    }

    ModbusRtuServer_IncrementCounter(&server_snapshot.overflow_count);
    server_snapshot.receive_length = 0U;
    server_snapshot.receive_state =
        MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE;
    last_byte_timestamp_us = timestamp_us;
}

void ModbusRtuServer_Process(uint32_t now_us)
{
    uint32_t silence_us;

    if (!server_snapshot.ready ||
        (server_snapshot.receive_state == MODBUS_RTU_RECEIVE_IDLE))
    {
        return;
    }

    silence_us = (uint32_t)(now_us - last_byte_timestamp_us);

    if (silence_us < server_configuration.inter_frame_timeout_us)
    {
        return;
    }

    if (server_snapshot.receive_state == MODBUS_RTU_RECEIVE_FRAME)
    {
        ModbusRtuServer_FinalizeFrame();
    }

    server_snapshot.receive_length = 0U;
    server_snapshot.receive_state = MODBUS_RTU_RECEIVE_IDLE;
}

bool ModbusRtuServer_GetPendingResponse(
    const uint8_t **data,
    uint16_t *length
)
{
    if ((data == NULL) ||
        (length == NULL) ||
        !server_snapshot.ready ||
        !server_snapshot.response_pending)
    {
        return false;
    }

    *data = response_buffer;
    *length = server_snapshot.response_length;
    return true;
}

bool ModbusRtuServer_AcknowledgeResponse(void)
{
    if (!server_snapshot.response_pending)
    {
        return false;
    }

    server_snapshot.response_pending = false;
    server_snapshot.response_length = 0U;
    return true;
}

bool ModbusRtuServer_GetSnapshot(ModbusRtuServerSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = server_snapshot;
    return true;
}

const char *ModbusRtuServer_ReceiveStateToString(
    ModbusRtuReceiveState state
)
{
    switch (state)
    {
        case MODBUS_RTU_RECEIVE_IDLE:
            return "IDLE";

        case MODBUS_RTU_RECEIVE_FRAME:
            return "FRAME";

        case MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE:
            return "DISCARD_UNTIL_SILENCE";

        default:
            return "UNKNOWN";
    }
}
