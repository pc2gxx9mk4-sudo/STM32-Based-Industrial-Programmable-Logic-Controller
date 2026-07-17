/**
 * @file modbus_rtu_server.h
 * @brief Provides a bounded HAL-independent Modbus RTU server core.
 */

#ifndef MODBUS_RTU_SERVER_H
#define MODBUS_RTU_SERVER_H

#include <stdbool.h>
#include <stdint.h>

#define MODBUS_RTU_MAX_ADU_SIZE          256U
#define MODBUS_RTU_MAX_READ_REGISTERS    125U

/**
 * @brief Result returned by a read-only register provider.
 */
typedef enum
{
    MODBUS_REGISTER_READ_OK = 0,
    MODBUS_REGISTER_READ_ILLEGAL_ADDRESS,
    MODBUS_REGISTER_READ_SERVER_FAILURE
} ModbusRegisterReadResult;

/**
 * @brief Reads one contiguous register range into caller-owned storage.
 *
 * @param context Optional provider-owned context.
 * @param start_address Zero-based first register address.
 * @param quantity Number of registers requested.
 * @param registers Destination with capacity for quantity registers.
 * @return Provider result used to construct a response or exception.
 */
typedef ModbusRegisterReadResult (*ModbusRegisterReadCallback)(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
);

/**
 * @brief Immutable server configuration copied during initialization.
 */
typedef struct
{
    uint8_t unit_address;
    uint32_t inter_character_timeout_us;
    uint32_t inter_frame_timeout_us;
    ModbusRegisterReadCallback read_holding_registers;
    ModbusRegisterReadCallback read_input_registers;
    void *register_context;
} ModbusRtuServerConfiguration;

/**
 * @brief Public RTU receive state.
 */
typedef enum
{
    MODBUS_RTU_RECEIVE_IDLE = 0,
    MODBUS_RTU_RECEIVE_FRAME,
    MODBUS_RTU_RECEIVE_DISCARD_UNTIL_SILENCE
} ModbusRtuReceiveState;

/**
 * @brief Read-only server state and saturating counters.
 */
typedef struct
{
    bool ready;
    bool response_pending;
    uint8_t unit_address;
    ModbusRtuReceiveState receive_state;
    uint16_t receive_length;
    uint16_t response_length;
    uint32_t received_byte_count;
    uint32_t completed_frame_count;
    uint32_t addressed_frame_count;
    uint32_t foreign_frame_count;
    uint32_t broadcast_frame_count;
    uint32_t crc_error_count;
    uint32_t length_error_count;
    uint32_t invalid_value_count;
    uint32_t gap_error_count;
    uint32_t overflow_count;
    uint32_t busy_drop_count;
    uint32_t exception_response_count;
    uint32_t response_count;
    uint32_t register_failure_count;
} ModbusRtuServerSnapshot;

/**
 * @brief Initializes the fixed-capacity RTU server.
 *
 * @return true when the complete configuration is valid; otherwise false.
 */
bool ModbusRtuServer_Init(
    const ModbusRtuServerConfiguration *configuration
);

/**
 * @brief Submits one received byte from normal application context.
 *
 * @param byte Received RTU byte.
 * @param timestamp_us Unsigned microsecond arrival timestamp.
 */
void ModbusRtuServer_ReceiveByte(
    uint8_t byte,
    uint32_t timestamp_us
);

/**
 * @brief Notifies the core that physical RX data was lost.
 *
 * The current frame is discarded until a complete inter-frame silence.
 */
void ModbusRtuServer_NotifyReceiveOverflow(uint32_t timestamp_us);

/**
 * @brief Completes frame and discard timeouts without blocking.
 */
void ModbusRtuServer_Process(uint32_t now_us);

/**
 * @brief Returns a retained response without consuming it.
 *
 * @param data Destination for the internal read-only buffer pointer.
 * @param length Destination for the response length.
 * @return true when a complete response is pending; otherwise false.
 */
bool ModbusRtuServer_GetPendingResponse(
    const uint8_t **data,
    uint16_t *length
);

/**
 * @brief Releases a response after a physical service accepts a full copy.
 *
 * @return true when a pending response was released; otherwise false.
 */
bool ModbusRtuServer_AcknowledgeResponse(void);

/**
 * @brief Copies the current diagnostic snapshot.
 */
bool ModbusRtuServer_GetSnapshot(ModbusRtuServerSnapshot *snapshot);

/**
 * @brief Calculates CRC-16/Modbus over a bounded byte sequence.
 */
uint16_t ModbusRtuServer_CalculateCrc(
    const uint8_t *data,
    uint16_t length
);

/**
 * @brief Converts a receive state to stable English diagnostic text.
 */
const char *ModbusRtuServer_ReceiveStateToString(
    ModbusRtuReceiveState state
);

#endif /* MODBUS_RTU_SERVER_H */
