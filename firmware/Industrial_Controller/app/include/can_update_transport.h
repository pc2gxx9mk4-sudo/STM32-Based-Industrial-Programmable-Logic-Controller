/**
 * @file can_update_transport.h
 * @brief Defines the separate CAN application-staging transport protocol.
 */

#ifndef CAN_UPDATE_TRANSPORT_H
#define CAN_UPDATE_TRANSPORT_H

#include "can_protocol_definition.h"
#include "can_service.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Independent update-transport protocol version 1.0. */
#define CAN_UPDATE_PROTOCOL_VERSION 0x10U

/** @brief Node identifier shared with the application protocol. */
#define CAN_UPDATE_NODE_ID CAN_PROTOCOL_NODE_ID

/** @brief Update control-request identifier block. */
#define CAN_UPDATE_CONTROL_REQUEST_BASE_ID 0x300U

/** @brief Update data-request identifier block. */
#define CAN_UPDATE_DATA_REQUEST_BASE_ID 0x320U

/** @brief Update response identifier block. */
#define CAN_UPDATE_RESPONSE_BASE_ID 0x340U

/** @brief Node-specific update control-request identifier. */
#define CAN_UPDATE_CONTROL_REQUEST_ID \
    (CAN_UPDATE_CONTROL_REQUEST_BASE_ID + CAN_UPDATE_NODE_ID)

/** @brief Node-specific update data-request identifier. */
#define CAN_UPDATE_DATA_REQUEST_ID \
    (CAN_UPDATE_DATA_REQUEST_BASE_ID + CAN_UPDATE_NODE_ID)

/** @brief Node-specific update response identifier. */
#define CAN_UPDATE_RESPONSE_ID \
    (CAN_UPDATE_RESPONSE_BASE_ID + CAN_UPDATE_NODE_ID)

/** @brief Fixed classic-CAN request/response length. */
#define CAN_UPDATE_FRAME_LENGTH 8U

/** @brief Exact serialized descriptor length. */
#define CAN_UPDATE_DESCRIPTOR_LENGTH 114U

/** @brief Descriptor format identifier. */
#define CAN_UPDATE_DESCRIPTOR_FORMAT 1U

/** @brief Four data bytes carried in each transfer frame. */
#define CAN_UPDATE_DATA_BYTES_PER_BLOCK 4U

/** @brief Control request opcodes. */
typedef enum
{
    CAN_UPDATE_OPCODE_BEGIN_DESCRIPTOR = 0x01U,
    CAN_UPDATE_OPCODE_OPEN = 0x02U,
    CAN_UPDATE_OPCODE_KEEPALIVE = 0x03U,
    CAN_UPDATE_OPCODE_FINALIZE = 0x04U,
    CAN_UPDATE_OPCODE_ABORT = 0x05U,
    CAN_UPDATE_OPCODE_GET_STATUS = 0x06U,
    CAN_UPDATE_OPCODE_DATA_ACK = 0x80U
} CanUpdateOpcode;

/** @brief Stable wire-level result values. */
typedef enum
{
    CAN_UPDATE_RESULT_OK = 0x00U,
    CAN_UPDATE_RESULT_INVALID_VERSION = 0x01U,
    CAN_UPDATE_RESULT_INVALID_LENGTH = 0x02U,
    CAN_UPDATE_RESULT_UNSUPPORTED_OPCODE = 0x03U,
    CAN_UPDATE_RESULT_INVALID_PARAMETER = 0x04U,
    CAN_UPDATE_RESULT_RESERVED_NONZERO = 0x05U,
    CAN_UPDATE_RESULT_BUSY = 0x06U,
    CAN_UPDATE_RESULT_INVALID_SESSION = 0x07U,
    CAN_UPDATE_RESULT_UNAUTHORIZED = 0x08U,
    CAN_UPDATE_RESULT_NOT_READY = 0x09U,
    CAN_UPDATE_RESULT_OUT_OF_ORDER = 0x0AU,
    CAN_UPDATE_RESULT_INTERNAL_ERROR = 0x0BU,
    CAN_UPDATE_RESULT_TX_BUSY = 0x0CU,
    CAN_UPDATE_RESULT_TIMEOUT = 0x0DU,
    CAN_UPDATE_RESULT_STORAGE_FAILURE = 0x0EU,
    CAN_UPDATE_RESULT_DUPLICATE_CONFLICT = 0x0FU
} CanUpdateResult;

/** @brief Transport-visible lifecycle state. */
typedef enum
{
    CAN_UPDATE_STATE_DISABLED = 0x00U,
    CAN_UPDATE_STATE_IDLE = 0x01U,
    CAN_UPDATE_STATE_RECEIVING_DESCRIPTOR = 0x02U,
    CAN_UPDATE_STATE_DESCRIPTOR_READY = 0x03U,
    CAN_UPDATE_STATE_PREPARING = 0x04U,
    CAN_UPDATE_STATE_READY_FOR_IMAGE = 0x05U,
    CAN_UPDATE_STATE_RECEIVING_IMAGE = 0x06U,
    CAN_UPDATE_STATE_WRITING = 0x07U,
    CAN_UPDATE_STATE_READY_TO_FINALIZE = 0x08U,
    CAN_UPDATE_STATE_FINALIZING = 0x09U,
    CAN_UPDATE_STATE_ABORTING = 0x0AU,
    CAN_UPDATE_STATE_COMPLETE = 0x0BU,
    CAN_UPDATE_STATE_FAILED = 0x0CU
} CanUpdateState;

/** @brief Cached, read-only transport diagnostics. */
typedef struct
{
    bool initialized;
    bool ready;
    bool descriptor_active;
    bool session_active;
    CanUpdateState state;
    CanUpdateResult last_result;
    uint8_t client_id;
    uint8_t session_token;
    uint8_t target_slot;
    uint16_t descriptor_bytes_received;
    uint32_t image_bytes_received;
    uint32_t expected_image_length;
    uint16_t page_buffer_length;
    uint32_t next_descriptor_block;
    uint32_t next_image_block;
    uint8_t response_queue_depth;
    uint32_t initialization_attempts;
    uint32_t control_requests;
    uint32_t data_requests;
    uint32_t accepted_control_requests;
    uint32_t accepted_data_blocks;
    uint32_t malformed_requests;
    uint32_t duplicate_replays;
    uint32_t duplicate_conflicts;
    uint32_t out_of_order_blocks;
    uint32_t queue_full_drops;
    uint32_t transmit_attempts;
    uint32_t successful_transmissions;
    uint32_t failed_transmit_attempts;
    uint32_t observed_loopback_responses;
    uint32_t coordinator_failures;
} CanUpdateTransportSnapshot;

/** @brief Initializes the update transport after CAN and coordinator startup. */
bool CanUpdateTransport_Init(void);

/**
 * @brief Handles one frame routed by CanDispatcher.
 *
 * @param frame Received frame.
 * @return true when the identifier belongs to this transport.
 */
bool CanUpdateTransport_HandleFrame(const CanFrame *frame);

/** @brief Attempts one response transmission and observes coordinator state. */
void CanUpdateTransport_Process(void);

/** @brief Reports transport initialization readiness. */
bool CanUpdateTransport_IsReady(void);

/** @brief Copies cached transport diagnostics without media access. */
bool CanUpdateTransport_GetSnapshot(
    CanUpdateTransportSnapshot *snapshot
);

/** @brief Converts a transport state to a stable English string. */
const char *CanUpdateTransport_StateToString(CanUpdateState state);

/** @brief Converts a transport result to a stable English string. */
const char *CanUpdateTransport_ResultToString(CanUpdateResult result);

_Static_assert(
    CAN_UPDATE_CONTROL_REQUEST_ID <= 0x7FFU,
    "CAN update control ID exceeds standard CAN"
);
_Static_assert(
    CAN_UPDATE_DATA_REQUEST_ID <= 0x7FFU,
    "CAN update data ID exceeds standard CAN"
);
_Static_assert(
    CAN_UPDATE_RESPONSE_ID <= 0x7FFU,
    "CAN update response ID exceeds standard CAN"
);
_Static_assert(
    CAN_UPDATE_FRAME_LENGTH == CAN_SERVICE_MAX_DATA_LENGTH,
    "CAN update frames must use the full classic-CAN payload"
);

#endif /* CAN_UPDATE_TRANSPORT_H */
