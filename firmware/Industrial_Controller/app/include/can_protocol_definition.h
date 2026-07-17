/**
 * @file can_protocol_definition.h
 * @brief Defines stable wire-level constants for the CAN application protocol.
 */

#ifndef CAN_PROTOCOL_DEFINITION_H
#define CAN_PROTOCOL_DEFINITION_H

#include <stdint.h>

/**
 * @brief Encoded application protocol version 1.0.
 *
 * Bits 7:4 contain the major version and bits 3:0 contain the minor version.
 */
#define CAN_PROTOCOL_VERSION                 0x10U

/**
 * @brief Prototype controller node identifier.
 *
 * Production firmware shall eventually obtain this value from validated
 * configuration or manufacturing data.
 */
#define CAN_PROTOCOL_NODE_ID                 1U

/**
 * @brief Standard CAN identifier blocks assigned by the protocol.
 */
#define CAN_PROTOCOL_REQUEST_BASE_ID         0x200U
#define CAN_PROTOCOL_RESPONSE_BASE_ID        0x220U
#define CAN_PROTOCOL_STATUS_BASE_ID          0x240U
#define CAN_PROTOCOL_ANALOG_BASE_ID          0x260U
#define CAN_PROTOCOL_FAULT_EVENT_BASE_ID     0x280U
#define CAN_PROTOCOL_DIAGNOSTIC_BASE_ID      0x2A0U

/**
 * @brief Node-specific CAN identifiers used by the prototype.
 */
#define CAN_PROTOCOL_REQUEST_ID              \
    (CAN_PROTOCOL_REQUEST_BASE_ID +          \
     CAN_PROTOCOL_NODE_ID)

#define CAN_PROTOCOL_RESPONSE_ID             \
    (CAN_PROTOCOL_RESPONSE_BASE_ID +         \
     CAN_PROTOCOL_NODE_ID)

#define CAN_PROTOCOL_STATUS_ID               \
    (CAN_PROTOCOL_STATUS_BASE_ID +           \
     CAN_PROTOCOL_NODE_ID)

#define CAN_PROTOCOL_ANALOG_ID               \
    (CAN_PROTOCOL_ANALOG_BASE_ID +           \
     CAN_PROTOCOL_NODE_ID)

#define CAN_PROTOCOL_FAULT_EVENT_ID          \
    (CAN_PROTOCOL_FAULT_EVENT_BASE_ID +      \
     CAN_PROTOCOL_NODE_ID)

#define CAN_PROTOCOL_DIAGNOSTIC_ID           \
    (CAN_PROTOCOL_DIAGNOSTIC_BASE_ID +       \
     CAN_PROTOCOL_NODE_ID)

/**
 * @brief Required payload size for command requests and responses.
 */
#define CAN_PROTOCOL_FRAME_LENGTH            8U

/**
 * @brief Default periodic telemetry intervals in milliseconds.
 */
#define CAN_PROTOCOL_STATUS_PERIOD_MS         100U
#define CAN_PROTOCOL_ANALOG_PERIOD_MS         500U
#define CAN_PROTOCOL_DIAGNOSTIC_PERIOD_MS     1000U

/**
 * @brief Minimum intervals enforced for telemetry query commands.
 */
#define CAN_PROTOCOL_GET_STATUS_INTERVAL_MS       20U
#define CAN_PROTOCOL_GET_ANALOG_INTERVAL_MS       50U
#define CAN_PROTOCOL_GET_DIAGNOSTICS_INTERVAL_MS  100U

/**
 * @brief Stable status-frame flag masks.
 */
#define CAN_PROTOCOL_STATUS_PWM_READY             (1U << 0U)
#define CAN_PROTOCOL_STATUS_OUTPUT_ENABLED        (1U << 1U)
#define CAN_PROTOCOL_STATUS_CONTROL_ACTIVE        (1U << 2U)
#define CAN_PROTOCOL_STATUS_ANALOG_VALID          (1U << 3U)
#define CAN_PROTOCOL_STATUS_CAN_WARNING           (1U << 4U)
#define CAN_PROTOCOL_STATUS_CAN_PASSIVE           (1U << 5U)
#define CAN_PROTOCOL_STATUS_CAN_BUS_OFF            (1U << 6U)
#define CAN_PROTOCOL_STATUS_WATCHDOG_RESET         (1U << 7U)

/**
 * @brief Stable analog quality flag masks.
 */
#define CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID      (1U << 0U)
#define CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED     (1U << 1U)
#define CAN_PROTOCOL_ANALOG_UNDER_RANGE            (1U << 2U)
#define CAN_PROTOCOL_ANALOG_OVER_RANGE             (1U << 3U)

/**
 * @brief Stable diagnostic telemetry flag masks.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_CAN_READY          (1U << 0U)
#define CAN_PROTOCOL_DIAGNOSTIC_PROTOCOL_READY     (1U << 1U)
#define CAN_PROTOCOL_DIAGNOSTIC_CONTROL_ACTIVE     (1U << 2U)
#define CAN_PROTOCOL_DIAGNOSTIC_TIMEOUT_OCCURRED   (1U << 3U)
#define CAN_PROTOCOL_DIAGNOSTIC_RESPONSE_TX_FAILED (1U << 4U)
#define CAN_PROTOCOL_DIAGNOSTIC_INVALID_REQUEST    (1U << 5U)
#define CAN_PROTOCOL_DIAGNOSTIC_DUPLICATE_CONFLICT (1U << 6U)
#define CAN_PROTOCOL_DIAGNOSTIC_INTERNAL_ERROR     (1U << 7U)

/**
 * @brief Stable command opcodes exposed on the CAN interface.
 */
typedef enum
{
    CAN_PROTOCOL_COMMAND_PING = 0x01U,

    CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL = 0x10U,
    CAN_PROTOCOL_COMMAND_KEEPALIVE = 0x11U,
    CAN_PROTOCOL_COMMAND_RELEASE_CONTROL = 0x12U,

    CAN_PROTOCOL_COMMAND_RUN = 0x20U,
    CAN_PROTOCOL_COMMAND_STANDBY = 0x21U,
    CAN_PROTOCOL_COMMAND_CLEAR_FAULT = 0x22U,

    CAN_PROTOCOL_COMMAND_SET_PWM_DUTY = 0x30U,
    CAN_PROTOCOL_COMMAND_GET_STATUS = 0x31U,
    CAN_PROTOCOL_COMMAND_GET_ANALOG = 0x32U,
    CAN_PROTOCOL_COMMAND_GET_DIAGNOSTICS = 0x33U
} CanProtocolCommand;

/**
 * @brief Stable analog range values exposed on the CAN interface.
 */
typedef enum
{
    CAN_PROTOCOL_ANALOG_RANGE_NORMAL = 0x00U,
    CAN_PROTOCOL_ANALOG_RANGE_UNDER = 0x01U,
    CAN_PROTOCOL_ANALOG_RANGE_OVER = 0x02U,
    CAN_PROTOCOL_ANALOG_RANGE_NOT_VALID = 0x03U,
    CAN_PROTOCOL_ANALOG_RANGE_UNKNOWN = 0xFFU
} CanProtocolAnalogRangeCode;

/**
 * @brief Stable fault-event types exposed on the CAN interface.
 */
typedef enum
{
    CAN_PROTOCOL_EVENT_FAULT_ACTIVATED = 0x01U,
    CAN_PROTOCOL_EVENT_FAULT_CLEARED = 0x02U,
    CAN_PROTOCOL_EVENT_COMMUNICATION_TIMEOUT = 0x03U,
    CAN_PROTOCOL_EVENT_CAN_BUS_OFF = 0x04U,
    CAN_PROTOCOL_EVENT_WATCHDOG_RESET = 0x05U
} CanProtocolEventType;

/**
 * @brief Diagnostic page identifiers accepted by GET_DIAGNOSTICS.
 */
typedef enum
{
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_RECEIVED_REQUESTS = 0U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_ACCEPTED_REQUESTS = 1U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_REJECTED_REQUESTS = 2U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_DUPLICATE_REQUESTS = 3U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_DUPLICATE_CONFLICTS = 4U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_RESPONSE_TX_FAILURES = 5U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_COMMUNICATION_TIMEOUTS = 6U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_INTERNAL_ERRORS = 7U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_TX_SUCCESS = 8U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_RX_SUCCESS = 9U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_TX_MAILBOX_BUSY = 10U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_TX_FAILURES = 11U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_RX_FAILURES = 12U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_ERROR_COUNTERS = 13U,
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_COUNT = 14U
} CanProtocolDiagnosticPage;

/**
 * @brief Stable command result codes exposed on the CAN interface.
 */
typedef enum
{
    CAN_PROTOCOL_RESULT_OK = 0x00U,
    CAN_PROTOCOL_RESULT_INVALID_VERSION = 0x01U,
    CAN_PROTOCOL_RESULT_INVALID_LENGTH = 0x02U,
    CAN_PROTOCOL_RESULT_UNSUPPORTED_COMMAND = 0x03U,
    CAN_PROTOCOL_RESULT_INVALID_PARAMETER = 0x04U,
    CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO = 0x05U,
    CAN_PROTOCOL_RESULT_INVALID_STATE = 0x06U,
    CAN_PROTOCOL_RESULT_ACTIVE_FAULT = 0x07U,
    CAN_PROTOCOL_RESULT_CONTROL_NOT_OWNED = 0x08U,
    CAN_PROTOCOL_RESULT_INVALID_SESSION = 0x09U,
    CAN_PROTOCOL_RESULT_CONTROL_BUSY = 0x0AU,
    CAN_PROTOCOL_RESULT_NOT_READY = 0x0BU,
    CAN_PROTOCOL_RESULT_TX_BUSY = 0x0CU,
    CAN_PROTOCOL_RESULT_INTERNAL_ERROR = 0x0DU,
    CAN_PROTOCOL_RESULT_DUPLICATE_CONFLICT = 0x0EU,
    CAN_PROTOCOL_RESULT_RATE_LIMITED = 0x0FU
} CanProtocolResult;

/**
 * @brief Stable controller state codes exposed by the CAN protocol.
 */
typedef enum
{
    CAN_PROTOCOL_STATE_INITIALIZING = 0x00U,
    CAN_PROTOCOL_STATE_STANDBY = 0x01U,
    CAN_PROTOCOL_STATE_RUNNING = 0x02U,
    CAN_PROTOCOL_STATE_FAULT = 0x03U,
    CAN_PROTOCOL_STATE_MAINTENANCE = 0x04U,
    CAN_PROTOCOL_STATE_BOOTLOADER = 0x05U,
    CAN_PROTOCOL_STATE_UNKNOWN = 0xFFU
} CanProtocolStateCode;

/**
 * @brief Stable fault codes exposed by the CAN protocol.
 */
typedef enum
{
    CAN_PROTOCOL_FAULT_NONE = 0x00U,
    CAN_PROTOCOL_FAULT_DIAGNOSTIC_TEST = 0x01U,
    CAN_PROTOCOL_FAULT_SAFETY_INPUT = 0x02U,
    CAN_PROTOCOL_FAULT_ANALOG_UNDERVOLTAGE = 0x03U,
    CAN_PROTOCOL_FAULT_ANALOG_OVERVOLTAGE = 0x04U,
    CAN_PROTOCOL_FAULT_COMMUNICATION_TIMEOUT = 0x05U,
    CAN_PROTOCOL_FAULT_WATCHDOG_RESET = 0x06U,
    CAN_PROTOCOL_FAULT_INTERNAL_MONITOR = 0x07U,
    CAN_PROTOCOL_FAULT_CAN_BUS_OFF = 0x08U,
    CAN_PROTOCOL_FAULT_INTERNAL_UNMAPPED = 0xFEU,
    CAN_PROTOCOL_FAULT_UNKNOWN = 0xFFU
} CanProtocolFaultCode;

/*
 * Compile-time validation prevents protocol configuration from silently
 * exceeding the 11-bit standard-CAN identifier allocation.
 */
_Static_assert(
    CAN_PROTOCOL_NODE_ID >= 1U,
    "CAN protocol node ID must not be zero"
);

_Static_assert(
    CAN_PROTOCOL_NODE_ID <= 31U,
    "CAN protocol node ID exceeds five-bit allocation"
);

_Static_assert(
    CAN_PROTOCOL_REQUEST_ID <= 0x7FFU,
    "CAN protocol request ID exceeds standard CAN range"
);

_Static_assert(
    CAN_PROTOCOL_RESPONSE_ID <= 0x7FFU,
    "CAN protocol response ID exceeds standard CAN range"
);

_Static_assert(
    CAN_PROTOCOL_STATUS_ID <= 0x7FFU,
    "CAN protocol status ID exceeds standard CAN range"
);

_Static_assert(
    CAN_PROTOCOL_ANALOG_ID <= 0x7FFU,
    "CAN protocol analog ID exceeds standard CAN range"
);

_Static_assert(
    CAN_PROTOCOL_FAULT_EVENT_ID <= 0x7FFU,
    "CAN protocol fault-event ID exceeds standard CAN range"
);

_Static_assert(
    CAN_PROTOCOL_DIAGNOSTIC_ID <= 0x7FFU,
    "CAN protocol diagnostic ID exceeds standard CAN range"
);

_Static_assert(
    CAN_PROTOCOL_DIAGNOSTIC_PAGE_COUNT <= 0x100U,
    "Diagnostic page count exceeds one-byte request field"
);

#endif /* CAN_PROTOCOL_DEFINITION_H */
