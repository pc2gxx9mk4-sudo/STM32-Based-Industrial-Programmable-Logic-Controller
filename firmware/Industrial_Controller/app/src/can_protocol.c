/**
 * @file can_protocol.c
 * @brief Implements the application-level CAN control protocol.
 */

#include "can_protocol.h"

#include "analog_monitor.h"
#include "can_addressing.h"
#include "can_control_lease.h"
#include "fault_manager.h"
#include "firmware_version.h"
#include "maintenance_authorization.h"
#include "output_control.h"
#include "pwm_control.h"
#include "reset_diagnostics.h"
#include "safety_input.h"
#include "system_state_machine.h"

#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * @brief Number of responses retained by the bounded static queue.
 *
 * The queue prevents temporary CAN mailbox contention from immediately
 * discarding command responses. Dynamic allocation is intentionally avoided.
 */
#define CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY  4U

/**
 * @brief Time during which the most recent request remains duplicate-sensitive.
 */
#define CAN_PROTOCOL_DUPLICATE_CACHE_MS       1000U

/**
 * @brief Highest valid PWM duty-cycle percentage.
 */
#define CAN_PROTOCOL_MAX_PWM_PERCENT          100U

_Static_assert(
    CAN_PROTOCOL_FRAME_LENGTH ==
        CAN_SERVICE_MAX_DATA_LENGTH,
    "Protocol frame length must match Classic CAN payload capacity"
);

_Static_assert(
    CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY <=
        UINT8_MAX,
    "Response queue index exceeds uint8_t range"
);

/**
 * @brief Cached request and response used for duplicate suppression.
 */
typedef struct
{
    bool valid;

    uint8_t client_id;
    uint8_t sequence;
    uint8_t request_data[CAN_PROTOCOL_FRAME_LENGTH];

    CanFrame response;

    uint32_t timestamp_ms;
} CanProtocolDuplicateCache;

/**
 * @brief State for one wraparound-safe query rate limiter.
 */
typedef struct
{
    bool accepted_once;
    uint32_t last_accepted_tick_ms;
} CanProtocolRateLimiter;

/**
 * @brief Indicates whether protocol initialization completed successfully.
 */
static bool protocol_ready = false;

/**
 * @brief Application protocol diagnostic counters.
 */
static CanProtocolDiagnostics protocol_diagnostics;

/**
 * @brief Bounded queue containing responses waiting for transmission.
 */
static CanFrame response_queue[
    CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY
];

/**
 * @brief Index of the next response to transmit.
 */
static uint8_t response_queue_head = 0U;

/**
 * @brief Index where the next response will be inserted.
 */
static uint8_t response_queue_tail = 0U;

/**
 * @brief Number of responses currently stored in the queue.
 */
static uint8_t response_queue_count = 0U;

/**
 * @brief Cache of the most recently completed request and response.
 */
static CanProtocolDuplicateCache duplicate_cache;

/**
 * @brief Independent rate limiters for read-only telemetry queries.
 */
static CanProtocolRateLimiter get_status_rate_limiter;
static CanProtocolRateLimiter get_analog_rate_limiter;
static CanProtocolRateLimiter get_diagnostics_rate_limiter;

/**
 * @brief Last CAN bus-off entry already handled by the local safety path.
 */
static uint32_t last_handled_bus_off_entries = 0U;

/**
 * @brief Increments one counter without allowing unsigned wraparound.
 *
 * @param counter Counter to increment.
 */
static void CanProtocol_IncrementCounter(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter < UINT32_MAX))
    {
        (*counter)++;
    }
}

/**
 * @brief Checks whether every configured PWM channel is safely zero.
 *
 * @return true when all requested and applied values are zero.
 */
static bool CanProtocol_AreAllPwmChannelsSafe(void)
{
    PwmControlDiagnosticSnapshot snapshot;
    PwmControlChannel channel;

    if (!PwmControl_GetDiagnosticSnapshot(
            &snapshot))
    {
        return false;
    }

    for (channel = 0U;
         channel < snapshot.channel_count;
         channel++)
    {
        if ((snapshot.requested_percent[channel] != 0U) ||
            (snapshot.applied_percent[channel] != 0U))
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief Converts an internal system state to its stable protocol value.
 *
 * @param state Internal controller state.
 *
 * @return Stable protocol state code.
 */
uint8_t CanProtocol_EncodeSystemState(
    SystemState state
)
{
    switch (state)
    {
        case SYSTEM_STATE_INITIALIZING:
            return
                CAN_PROTOCOL_STATE_INITIALIZING;

        case SYSTEM_STATE_STANDBY:
            return
                CAN_PROTOCOL_STATE_STANDBY;

        case SYSTEM_STATE_RUNNING:
            return
                CAN_PROTOCOL_STATE_RUNNING;

        case SYSTEM_STATE_FAULT:
            return
                CAN_PROTOCOL_STATE_FAULT;

        default:
            return
                CAN_PROTOCOL_STATE_UNKNOWN;
    }
}

/**
 * @brief Converts an internal fault identifier to its stable protocol value.
 *
 * @param fault Internal fault identifier.
 *
 * @return Stable protocol fault code.
 */
uint8_t CanProtocol_EncodeFault(
    FaultId fault
)
{
    switch (fault)
    {
        case FAULT_NONE:
            return
                CAN_PROTOCOL_FAULT_NONE;

        case FAULT_DIAGNOSTIC_TEST:
            return
                CAN_PROTOCOL_FAULT_DIAGNOSTIC_TEST;

        case FAULT_SAFETY_INPUT:
            return
                CAN_PROTOCOL_FAULT_SAFETY_INPUT;

        case FAULT_ANALOG_UNDERVOLTAGE:
            return
                CAN_PROTOCOL_FAULT_ANALOG_UNDERVOLTAGE;

        case FAULT_ANALOG_OVERVOLTAGE:
            return
                CAN_PROTOCOL_FAULT_ANALOG_OVERVOLTAGE;

        case FAULT_OUTPUT_CONTROL:
            return
                CAN_PROTOCOL_FAULT_INTERNAL_MONITOR;

        case FAULT_ANALOG_MEASUREMENT_INVALID:
            return
                CAN_PROTOCOL_FAULT_INTERNAL_MONITOR;

        default:
            return
                CAN_PROTOCOL_FAULT_INTERNAL_UNMAPPED;
    }
}

uint8_t CanProtocol_EncodeAnalogRange(
    const AnalogMonitorSnapshot *snapshot
)
{
    if ((snapshot == NULL) ||
        !snapshot->measurement_valid)
    {
        return CAN_PROTOCOL_ANALOG_RANGE_NOT_VALID;
    }

    switch (snapshot->range_status)
    {
        case ANALOG_RANGE_NORMAL:
            return CAN_PROTOCOL_ANALOG_RANGE_NORMAL;

        case ANALOG_RANGE_UNDERVOLTAGE:
            return CAN_PROTOCOL_ANALOG_RANGE_UNDER;

        case ANALOG_RANGE_OVERVOLTAGE:
            return CAN_PROTOCOL_ANALOG_RANGE_OVER;

        case ANALOG_RANGE_INITIALIZING:
        case ANALOG_RANGE_STALE:
            return CAN_PROTOCOL_ANALOG_RANGE_NOT_VALID;

        default:
            return CAN_PROTOCOL_ANALOG_RANGE_UNKNOWN;
    }
}

uint8_t CanProtocol_EncodeAnalogQuality(
    const AnalogMonitorSnapshot *snapshot
)
{
    uint8_t quality = 0U;

    if (snapshot == NULL)
    {
        return 0U;
    }

    if (snapshot->measurement_valid &&
        (snapshot->range_status !=
         ANALOG_RANGE_INITIALIZING) &&
        (snapshot->range_status !=
         ANALOG_RANGE_STALE))
    {
        quality |=
            CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID |
            CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED;
    }

    if (snapshot->range_status ==
        ANALOG_RANGE_UNDERVOLTAGE)
    {
        quality |=
            CAN_PROTOCOL_ANALOG_UNDER_RANGE;
    }
    else if (snapshot->range_status ==
             ANALOG_RANGE_OVERVOLTAGE)
    {
        quality |=
            CAN_PROTOCOL_ANALOG_OVER_RANGE;
    }

    return quality;
}

/**
 * @brief Saturates a 32-bit diagnostic counter to its 16-bit wire field.
 */
static uint16_t CanProtocol_SaturateUint16(
    uint32_t value
)
{
    if (value > UINT16_MAX)
    {
        return UINT16_MAX;
    }

    return (uint16_t)value;
}

/**
 * @brief Attempts to accept one request through a minimum-interval limiter.
 */
static bool CanProtocol_RateLimiterTryAccept(
    CanProtocolRateLimiter *rate_limiter,
    uint32_t minimum_interval_ms
)
{
    const uint32_t current_tick_ms =
        HAL_GetTick();

    if (rate_limiter == NULL)
    {
        return false;
    }

    if (rate_limiter->accepted_once &&
        ((uint32_t)(
            current_tick_ms -
            rate_limiter->last_accepted_tick_ms
        ) < minimum_interval_ms))
    {
        return false;
    }

    rate_limiter->accepted_once = true;
    rate_limiter->last_accepted_tick_ms =
        current_tick_ms;

    return true;
}

/**
 * @brief Converts a lease-operation result to a protocol result code.
 *
 * @param lease_result Internal control-lease result.
 *
 * @return Stable result code exposed on the CAN interface.
 */
static CanProtocolResult CanProtocol_MapLeaseResult(
    CanControlLeaseResult lease_result
)
{
    switch (lease_result)
    {
        case CAN_CONTROL_LEASE_RESULT_OK:
            return
                CAN_PROTOCOL_RESULT_OK;

        case CAN_CONTROL_LEASE_RESULT_NOT_INITIALIZED:
            return
                CAN_PROTOCOL_RESULT_NOT_READY;

        case CAN_CONTROL_LEASE_RESULT_INVALID_CLIENT:
        case CAN_CONTROL_LEASE_RESULT_INVALID_DURATION:
            return
                CAN_PROTOCOL_RESULT_INVALID_PARAMETER;

        case CAN_CONTROL_LEASE_RESULT_BUSY:
            return
                CAN_PROTOCOL_RESULT_CONTROL_BUSY;

        case CAN_CONTROL_LEASE_RESULT_NOT_ACTIVE:
        case CAN_CONTROL_LEASE_RESULT_NOT_OWNER:
            return
                CAN_PROTOCOL_RESULT_CONTROL_NOT_OWNED;

        case CAN_CONTROL_LEASE_RESULT_INVALID_TOKEN:
            return
                CAN_PROTOCOL_RESULT_INVALID_SESSION;

        case CAN_CONTROL_LEASE_RESULT_EXPIRATION_PENDING:
            return
                CAN_PROTOCOL_RESULT_NOT_READY;

        default:
            return
                CAN_PROTOCOL_RESULT_INTERNAL_ERROR;
    }
}

/**
 * @brief Checks whether a range of request bytes contains only zero.
 *
 * @param frame Request frame to inspect.
 * @param first_index First byte index to inspect.
 * @param last_index Last byte index to inspect, inclusive.
 *
 * @return true when all inspected bytes are zero.
 */
static bool CanProtocol_AreBytesZero(
    const CanFrame *frame,
    uint8_t first_index,
    uint8_t last_index
)
{
    uint8_t index;

    if ((frame == NULL) ||
        (first_index > last_index) ||
        (last_index >=
         CAN_SERVICE_MAX_DATA_LENGTH))
    {
        return false;
    }

    for (index = first_index;
         index <= last_index;
         index++)
    {
        if (frame->data[index] != 0U)
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief Reads one little-endian 16-bit value from two bytes.
 *
 * @param low_byte Least-significant byte.
 * @param high_byte Most-significant byte.
 *
 * @return Combined 16-bit value.
 */
static uint16_t CanProtocol_ReadUint16LittleEndian(
    uint8_t low_byte,
    uint8_t high_byte
)
{
    return
        (uint16_t)low_byte |
        ((uint16_t)high_byte << 8U);
}

/**
 * @brief Writes one 16-bit value into two little-endian response bytes.
 *
 * @param value Value to encode.
 * @param low_byte Destination for the least-significant byte.
 * @param high_byte Destination for the most-significant byte.
 */
static void CanProtocol_WriteUint16LittleEndian(
    uint16_t value,
    uint8_t *low_byte,
    uint8_t *high_byte
)
{
    if ((low_byte == NULL) ||
        (high_byte == NULL))
    {
        return;
    }

    *low_byte =
        (uint8_t)(value & 0x00FFU);

    *high_byte =
        (uint8_t)(
            (value >> 8U) &
            0x00FFU
        );
}

/**
 * @brief Checks whether the received protocol version is supported.
 *
 * @param version Encoded protocol version.
 *
 * @return true when the version is supported.
 */
static bool CanProtocol_IsVersionSupported(
    uint8_t version
)
{
    return version ==
        CAN_PROTOCOL_VERSION;
}

/**
 * @brief Reports whether the response queue has capacity.
 *
 * Commands that modify controller state shall not execute unless space is
 * available for their response.
 *
 * @return true when another response can be stored.
 */
static bool CanProtocol_ResponseQueueHasSpace(void)
{
    return
        response_queue_count <
        CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY;
}

/**
 * @brief Adds one response frame to the bounded transmit queue.
 *
 * @param frame Complete response frame.
 *
 * @return true when the response was queued.
 */
static bool CanProtocol_QueueResponse(
    const CanFrame *frame
)
{
    if ((frame == NULL) ||
        !CanProtocol_ResponseQueueHasSpace())
    {
        CanProtocol_IncrementCounter(
            &protocol_diagnostics
                .response_transmit_failures
        );

        CanProtocol_IncrementCounter(
            &protocol_diagnostics.internal_errors
        );

        return false;
    }

    response_queue[response_queue_tail] =
        *frame;

    response_queue_tail++;

    if (response_queue_tail >=
        CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY)
    {
        response_queue_tail = 0U;
    }

    response_queue_count++;

    return true;
}

/**
 * @brief Creates the common portion of a command response.
 *
 * Missing fields are replaced with zero so malformed short frames still
 * produce deterministic response contents.
 *
 * @param request Original request.
 * @param result Initial response result.
 * @param response Destination response.
 */
static void CanProtocol_CreateResponse(
    const CanFrame *request,
    CanProtocolResult result,
    CanFrame *response
)
{
    uint8_t sequence = 0U;
    uint8_t opcode = 0U;
    uint8_t client_id = 0U;

    if ((request == NULL) ||
        (response == NULL))
    {
        return;
    }

    if (request->data_length > 1U)
    {
        sequence =
            request->data[1];
    }

    if (request->data_length > 2U)
    {
        opcode =
            request->data[2];
    }

    if (request->data_length > 3U)
    {
        client_id =
            request->data[3];
    }

    memset(
        response,
        0,
        sizeof(*response)
    );

    response->id =
        CanAddressing_GetResponseId();

    response->id_type =
        CAN_ID_STANDARD;

    response->data_length =
        CAN_PROTOCOL_FRAME_LENGTH;

    response->data[0] =
        CAN_PROTOCOL_VERSION;

    response->data[1] =
        sequence;

    response->data[2] =
        opcode;

    response->data[3] =
        (uint8_t)result;

    response->data[4] =
        client_id;
}

/**
 * @brief Checks whether the duplicate cache is still active.
 *
 * @return true when the cached request remains inside its validity interval.
 */
static bool CanProtocol_IsDuplicateCacheActive(void)
{
    if (!duplicate_cache.valid)
    {
        return false;
    }

    return
        (uint32_t)(
            HAL_GetTick() -
            duplicate_cache.timestamp_ms
        ) <
        CAN_PROTOCOL_DUPLICATE_CACHE_MS;
}

/**
 * @brief Stores one completed request and its response.
 *
 * @param request Complete valid-length request.
 * @param response Response generated for the request.
 */
static void CanProtocol_UpdateDuplicateCache(
    const CanFrame *request,
    const CanFrame *response
)
{
    if ((request == NULL) ||
        (response == NULL) ||
        (request->data_length !=
         CAN_PROTOCOL_FRAME_LENGTH))
    {
        return;
    }

    duplicate_cache.valid = true;

    duplicate_cache.client_id =
        request->data[3];

    duplicate_cache.sequence =
        request->data[1];

    memcpy(
        duplicate_cache.request_data,
        request->data,
        CAN_PROTOCOL_FRAME_LENGTH
    );

    duplicate_cache.response =
        *response;

    duplicate_cache.timestamp_ms =
        HAL_GetTick();
}

/**
 * @brief Classifies the request against the duplicate cache.
 *
 * @param request Request to inspect.
 *
 * @return 0 for a new request, 1 for an identical duplicate,
 *         or 2 for a sequence conflict.
 */
static uint8_t CanProtocol_ClassifyDuplicate(
    const CanFrame *request
)
{
    if ((request == NULL) ||
        !CanProtocol_IsDuplicateCacheActive())
    {
        return 0U;
    }

    if ((request->data[3] !=
         duplicate_cache.client_id) ||
        (request->data[1] !=
         duplicate_cache.sequence))
    {
        return 0U;
    }

    if (memcmp(
            request->data,
            duplicate_cache.request_data,
            CAN_PROTOCOL_FRAME_LENGTH
        ) == 0)
    {
        return 1U;
    }

    return 2U;
}

/**
 * @brief Finalizes one request and queues its response.
 *
 * @param request Original request.
 * @param response Complete response.
 * @param result Command result.
 * @param update_duplicate_cache Whether the request shall enter the cache.
 */
static void CanProtocol_FinalizeRequest(
    const CanFrame *request,
    const CanFrame *response,
    CanProtocolResult result,
    bool update_duplicate_cache
)
{
    if (result ==
        CAN_PROTOCOL_RESULT_OK)
    {
        CanProtocol_IncrementCounter(
            &protocol_diagnostics.accepted_requests
        );
    }
    else
    {
        CanProtocol_IncrementCounter(
            &protocol_diagnostics.rejected_requests
        );
    }

    if (CanProtocol_QueueResponse(
            response) &&
        update_duplicate_cache)
    {
        CanProtocol_UpdateDuplicateCache(
            request,
            response
        );
    }
}

/**
 * @brief Forces remotely controlled behavior into a safe standby condition.
 *
 * The dedicated PWM safe-off path clears the requested value, applied value,
 * and timer compare register without waiting for ordinary ramp processing.
 *
 * @return true when the output is off and the controller is not RUNNING.
 */
static bool CanProtocol_EnterSafeStandby(void)
{
    bool transition_succeeded = true;

    PwmControl_ForceSafeOff();

    if (SystemStateMachine_GetState() ==
        SYSTEM_STATE_RUNNING)
    {
        transition_succeeded =
            SystemStateMachine_HandleEvent(
                SYSTEM_EVENT_STOP_REQUEST
            );
    }

    return
        transition_succeeded &&
        (SystemStateMachine_GetState() !=
         SYSTEM_STATE_RUNNING) &&
        CanProtocol_AreAllPwmChannelsSafe();
}

/**
 * @brief Validates ownership for a protected control command.
 *
 * @param request Complete request frame.
 *
 * @return Protocol result describing the ownership check.
 */
static CanProtocolResult CanProtocol_ValidateControlOwner(
    const CanFrame *request
)
{
    CanControlLeaseSnapshot lease_snapshot;

    if (request == NULL)
    {
        return
            CAN_PROTOCOL_RESULT_INTERNAL_ERROR;
    }

    if (!CanControlLease_GetSnapshot(
            &lease_snapshot) ||
        !lease_snapshot.initialized)
    {
        return
            CAN_PROTOCOL_RESULT_NOT_READY;
    }

    if (!lease_snapshot.active)
    {
        return
            CAN_PROTOCOL_RESULT_CONTROL_NOT_OWNED;
    }

    if (request->data[3] !=
        lease_snapshot.client_id)
    {
        return
            CAN_PROTOCOL_RESULT_CONTROL_NOT_OWNED;
    }

    if ((request->data[4] == 0U) ||
        (request->data[4] !=
         lease_snapshot.session_token))
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_SESSION;
    }

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a PING request.
 */
static CanProtocolResult CanProtocol_HandlePing(
    const CanFrame *request,
    CanFrame *response
)
{
    if (!CanProtocol_AreBytesZero(
            request,
            4U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    response->data[5] =
        (uint8_t)FIRMWARE_VERSION_MAJOR;

    response->data[6] =
        (uint8_t)FIRMWARE_VERSION_MINOR;

    response->data[7] =
        (uint8_t)FIRMWARE_VERSION_PATCH;

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles an ACQUIRE_CONTROL request.
 *
 * Request bytes 5 and 6 contain the requested duration in milliseconds.
 * Response byte 5 contains the session token, while bytes 6 and 7 contain
 * the accepted duration in milliseconds.
 */
static CanProtocolResult CanProtocol_HandleAcquireControl(
    const CanFrame *request,
    CanFrame *response
)
{
    CanControlLeaseResult lease_result;
    uint16_t requested_duration_ms;
    uint16_t effective_duration_ms = 0U;
    uint8_t session_token = 0U;

    if ((request->data[4] != 0U) ||
        (request->data[7] != 0U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    requested_duration_ms =
        CanProtocol_ReadUint16LittleEndian(
            request->data[5],
            request->data[6]
        );

    lease_result =
        CanControlLease_Acquire(
            request->data[3],
            requested_duration_ms,
            &session_token,
            &effective_duration_ms
        );

    if (lease_result !=
        CAN_CONTROL_LEASE_RESULT_OK)
    {
        return
            CanProtocol_MapLeaseResult(
                lease_result
            );
    }

    response->data[5] =
        session_token;

    CanProtocol_WriteUint16LittleEndian(
        effective_duration_ms,
        &response->data[6],
        &response->data[7]
    );

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a KEEPALIVE request.
 */
static CanProtocolResult CanProtocol_HandleKeepalive(
    const CanFrame *request,
    CanFrame *response
)
{
    CanControlLeaseResult lease_result;
    CanControlLeaseSnapshot lease_snapshot;

    if (!CanProtocol_AreBytesZero(
            request,
            5U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    lease_result =
        CanControlLease_Renew(
            request->data[3],
            request->data[4]
        );

    if (lease_result !=
        CAN_CONTROL_LEASE_RESULT_OK)
    {
        return
            CanProtocol_MapLeaseResult(
                lease_result
            );
    }

    if (!CanControlLease_GetSnapshot(
            &lease_snapshot))
    {
        return
            CAN_PROTOCOL_RESULT_INTERNAL_ERROR;
    }

    response->data[5] =
        lease_snapshot.session_token;

    CanProtocol_WriteUint16LittleEndian(
        lease_snapshot.remaining_duration_ms,
        &response->data[6],
        &response->data[7]
    );

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a RELEASE_CONTROL request.
 */
static CanProtocolResult CanProtocol_HandleReleaseControl(
    const CanFrame *request,
    CanFrame *response
)
{
    CanControlLeaseResult lease_result;

    (void)response;

    if (!CanProtocol_AreBytesZero(
            request,
            5U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    lease_result =
        CanControlLease_Release(
            request->data[3],
            request->data[4]
        );

    if (lease_result !=
        CAN_CONTROL_LEASE_RESULT_OK)
    {
        return
            CanProtocol_MapLeaseResult(
                lease_result
            );
    }

    if (!CanProtocol_EnterSafeStandby())
    {
        return
            CAN_PROTOCOL_RESULT_INTERNAL_ERROR;
    }

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a protected RUN request.
 */
static CanProtocolResult CanProtocol_HandleRun(
    const CanFrame *request,
    CanFrame *response
)
{
    CanProtocolResult ownership_result;

    if (!CanProtocol_AreBytesZero(
            request,
            5U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    ownership_result =
        CanProtocol_ValidateControlOwner(
            request
        );

    if (ownership_result !=
        CAN_PROTOCOL_RESULT_OK)
    {
        return ownership_result;
    }

    if (MaintenanceAuthorization_IsRunInhibited())
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_STATE;
    }

    if (FaultManager_IsActive())
    {
        return
            CAN_PROTOCOL_RESULT_ACTIVE_FAULT;
    }

    if (SafetyInput_IsActive())
    {
        return
            CAN_PROTOCOL_RESULT_ACTIVE_FAULT;
    }

    if (SystemStateMachine_GetState() !=
        SYSTEM_STATE_STANDBY)
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_STATE;
    }

    if (!SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_RUN_REQUEST))
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_STATE;
    }

    response->data[5] =
        CanProtocol_EncodeSystemState(
            SystemStateMachine_GetState()
        );

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a protected STANDBY request.
 */
static CanProtocolResult CanProtocol_HandleStandby(
    const CanFrame *request,
    CanFrame *response
)
{
    CanProtocolResult ownership_result;
    SystemState state;

    if (!CanProtocol_AreBytesZero(
            request,
            5U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    ownership_result =
        CanProtocol_ValidateControlOwner(
            request
        );

    if (ownership_result !=
        CAN_PROTOCOL_RESULT_OK)
    {
        return ownership_result;
    }

    state =
        SystemStateMachine_GetState();

    if (state ==
        SYSTEM_STATE_RUNNING)
    {
        PwmControl_ForceSafeOff();

        if (!SystemStateMachine_HandleEvent(
                SYSTEM_EVENT_STOP_REQUEST))
        {
            return
                CAN_PROTOCOL_RESULT_INVALID_STATE;
        }
    }
    else if (state !=
             SYSTEM_STATE_STANDBY)
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_STATE;
    }
    else
    {
        PwmControl_ForceSafeOff();
    }

    response->data[5] =
        CanProtocol_EncodeSystemState(
            SystemStateMachine_GetState()
        );

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a protected CLEAR_FAULT request.
 */
static CanProtocolResult CanProtocol_HandleClearFault(
    const CanFrame *request,
    CanFrame *response
)
{
    CanProtocolResult ownership_result;

    if (!CanProtocol_AreBytesZero(
            request,
            5U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    ownership_result =
        CanProtocol_ValidateControlOwner(
            request
        );

    if (ownership_result !=
        CAN_PROTOCOL_RESULT_OK)
    {
        return ownership_result;
    }

    if (!FaultManager_IsActive())
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_STATE;
    }

    if (!FaultManager_Clear())
    {
        return
            CAN_PROTOCOL_RESULT_ACTIVE_FAULT;
    }

    response->data[5] =
        CanProtocol_EncodeSystemState(
            SystemStateMachine_GetState()
        );

    response->data[6] =
        CanProtocol_EncodeFault(
            FaultManager_GetActiveFault()
        );

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a protected SET_PWM_DUTY request.
 */
static CanProtocolResult CanProtocol_HandleSetPwmDuty(
    const CanFrame *request,
    CanFrame *response
)
{
    CanProtocolResult ownership_result;
    uint8_t requested_duty;

    if (!CanProtocol_AreBytesZero(
            request,
            6U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    ownership_result =
        CanProtocol_ValidateControlOwner(
            request
        );

    if (ownership_result !=
        CAN_PROTOCOL_RESULT_OK)
    {
        return ownership_result;
    }

    requested_duty =
        request->data[5];

    if (requested_duty >
        CAN_PROTOCOL_MAX_PWM_PERCENT)
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_PARAMETER;
    }

    if (FaultManager_IsActive())
    {
        return
            CAN_PROTOCOL_RESULT_ACTIVE_FAULT;
    }

    if (!PwmControl_IsReady())
    {
        return
            CAN_PROTOCOL_RESULT_NOT_READY;
    }

    if (!PwmControl_SetDutyPercent(
            requested_duty))
    {
        return
            CAN_PROTOCOL_RESULT_INVALID_PARAMETER;
    }

    response->data[6] =
        PwmControl_GetRequestedDutyPercent();

    response->data[7] =
        PwmControl_GetAppliedDutyPercent();

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Builds the status flags returned by GET_STATUS.
 */
uint8_t CanProtocol_GetStatusFlags(void)
{
    AnalogMonitorSnapshot analog_snapshot;
    CanControlLeaseSnapshot lease_snapshot;
    CanServiceDiagnostics service_diagnostics;
    uint8_t status_flags = 0U;

    if (PwmControl_IsReady())
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_PWM_READY;
    }

    if (OutputControl_IsEnabled())
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_OUTPUT_ENABLED;
    }

    if (CanControlLease_GetSnapshot(
            &lease_snapshot) &&
        lease_snapshot.active)
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_CONTROL_ACTIVE;
    }

    if (AnalogMonitor_GetSnapshot(
            &analog_snapshot) &&
        analog_snapshot.measurement_valid)
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_ANALOG_VALID;
    }

    if (CanService_GetDiagnostics(
            &service_diagnostics))
    {
        if (service_diagnostics.error_warning_active)
        {
            status_flags |=
                CAN_PROTOCOL_STATUS_CAN_WARNING;
        }

        if (service_diagnostics.error_passive_active)
        {
            status_flags |=
                CAN_PROTOCOL_STATUS_CAN_PASSIVE;
        }

        if (service_diagnostics.bus_off_active ||
            service_diagnostics.bus_off_observed)
        {
            status_flags |=
                CAN_PROTOCOL_STATUS_CAN_BUS_OFF;
        }
    }

    if (ResetDiagnostics_GetCause() ==
        RESET_CAUSE_INDEPENDENT_WATCHDOG)
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_WATCHDOG_RESET;
    }

    return status_flags;
}

/**
 * @brief Handles a GET_STATUS request.
 */
static CanProtocolResult CanProtocol_HandleGetStatus(
    const CanFrame *request,
    CanFrame *response
)
{
    if (!CanProtocol_AreBytesZero(
            request,
            4U,
            7U))
    {
        return
            CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    if (!CanProtocol_RateLimiterTryAccept(
            &get_status_rate_limiter,
            CAN_PROTOCOL_GET_STATUS_INTERVAL_MS))
    {
        return CAN_PROTOCOL_RESULT_RATE_LIMITED;
    }

    response->data[5] =
        CanProtocol_EncodeSystemState(
            SystemStateMachine_GetState()
        );

    response->data[6] =
        CanProtocol_EncodeFault(
            FaultManager_GetActiveFault()
        );

    response->data[7] =
        CanProtocol_GetStatusFlags();

    return
        CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles a rate-limited GET_ANALOG request.
 */
static CanProtocolResult CanProtocol_HandleGetAnalog(
    const CanFrame *request,
    CanFrame *response
)
{
    AnalogMonitorSnapshot analog_snapshot;
    uint16_t voltage_mv;

    if (!CanProtocol_AreBytesZero(
            request,
            4U,
            7U))
    {
        return CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    if (!CanProtocol_RateLimiterTryAccept(
            &get_analog_rate_limiter,
            CAN_PROTOCOL_GET_ANALOG_INTERVAL_MS))
    {
        return CAN_PROTOCOL_RESULT_RATE_LIMITED;
    }

    if (!AnalogMonitor_GetSnapshot(
            &analog_snapshot))
    {
        return CAN_PROTOCOL_RESULT_NOT_READY;
    }

    voltage_mv =
        CanProtocol_SaturateUint16(
            analog_snapshot.voltage_mv
        );

    CanProtocol_WriteUint16LittleEndian(
        voltage_mv,
        &response->data[5],
        &response->data[6]
    );

    response->data[7] =
        CanProtocol_EncodeAnalogQuality(
            &analog_snapshot
        );

    return CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Handles one exact, rate-limited diagnostic page request.
 */
static CanProtocolResult CanProtocol_HandleGetDiagnostics(
    const CanFrame *request,
    CanFrame *response
)
{
    CanServiceDiagnostics service_diagnostics;
    uint32_t page_value = 0U;
    const uint8_t page = request->data[4];

    if (!CanProtocol_AreBytesZero(
            request,
            5U,
            7U))
    {
        return CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO;
    }

    if (page >=
        (uint8_t)CAN_PROTOCOL_DIAGNOSTIC_PAGE_COUNT)
    {
        return CAN_PROTOCOL_RESULT_INVALID_PARAMETER;
    }

    if (!CanProtocol_RateLimiterTryAccept(
            &get_diagnostics_rate_limiter,
            CAN_PROTOCOL_GET_DIAGNOSTICS_INTERVAL_MS))
    {
        return CAN_PROTOCOL_RESULT_RATE_LIMITED;
    }

    if (!CanService_GetDiagnostics(
            &service_diagnostics))
    {
        return CAN_PROTOCOL_RESULT_NOT_READY;
    }

    response->data[5] = page;

    switch ((CanProtocolDiagnosticPage)page)
    {
        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_RECEIVED_REQUESTS:
            page_value = protocol_diagnostics.received_requests;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_ACCEPTED_REQUESTS:
            page_value = protocol_diagnostics.accepted_requests;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_REJECTED_REQUESTS:
            page_value = protocol_diagnostics.rejected_requests;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_DUPLICATE_REQUESTS:
            page_value = protocol_diagnostics.duplicate_requests;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_DUPLICATE_CONFLICTS:
            page_value = protocol_diagnostics.duplicate_conflicts;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_RESPONSE_TX_FAILURES:
            page_value = protocol_diagnostics.response_transmit_failures;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_COMMUNICATION_TIMEOUTS:
            page_value = protocol_diagnostics.communication_timeouts;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_INTERNAL_ERRORS:
            page_value = protocol_diagnostics.internal_errors;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_TX_SUCCESS:
            page_value = service_diagnostics.successful_transmissions;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_RX_SUCCESS:
            page_value = service_diagnostics.successful_receptions;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_TX_MAILBOX_BUSY:
            page_value = service_diagnostics.transmit_mailbox_unavailable;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_TX_FAILURES:
            page_value = service_diagnostics.transmit_failures;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_RX_FAILURES:
            page_value = service_diagnostics.receive_failures;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_ERROR_COUNTERS:
            response->data[6] =
                service_diagnostics.receive_error_counter;

            response->data[7] =
                service_diagnostics.transmit_error_counter;

            return CAN_PROTOCOL_RESULT_OK;

        case CAN_PROTOCOL_DIAGNOSTIC_PAGE_COUNT:
        default:
            return CAN_PROTOCOL_RESULT_INVALID_PARAMETER;
    }

    CanProtocol_WriteUint16LittleEndian(
        CanProtocol_SaturateUint16(page_value),
        &response->data[6],
        &response->data[7]
    );

    return CAN_PROTOCOL_RESULT_OK;
}

/**
 * @brief Dispatches one validated request to its command handler.
 */
static CanProtocolResult CanProtocol_DispatchCommand(
    const CanFrame *request,
    CanFrame *response
)
{
    switch (request->data[2])
    {
        case CAN_PROTOCOL_COMMAND_PING:
            return
                CanProtocol_HandlePing(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL:
            return
                CanProtocol_HandleAcquireControl(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_KEEPALIVE:
            return
                CanProtocol_HandleKeepalive(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_RELEASE_CONTROL:
            return
                CanProtocol_HandleReleaseControl(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_RUN:
            return
                CanProtocol_HandleRun(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_STANDBY:
            return
                CanProtocol_HandleStandby(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_CLEAR_FAULT:
            return
                CanProtocol_HandleClearFault(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_SET_PWM_DUTY:
            return
                CanProtocol_HandleSetPwmDuty(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_GET_STATUS:
            return
                CanProtocol_HandleGetStatus(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_GET_ANALOG:
            return
                CanProtocol_HandleGetAnalog(
                    request,
                    response
                );

        case CAN_PROTOCOL_COMMAND_GET_DIAGNOSTICS:
            return
                CanProtocol_HandleGetDiagnostics(
                    request,
                    response
                );

        default:
            return
                CAN_PROTOCOL_RESULT_UNSUPPORTED_COMMAND;
    }
}

bool CanProtocol_Init(void)
{
    protocol_ready = false;

    memset(
        &protocol_diagnostics,
        0,
        sizeof(protocol_diagnostics)
    );

    memset(
        response_queue,
        0,
        sizeof(response_queue)
    );

    memset(
        &duplicate_cache,
        0,
        sizeof(duplicate_cache)
    );

    memset(
        &get_status_rate_limiter,
        0,
        sizeof(get_status_rate_limiter)
    );

    memset(
        &get_analog_rate_limiter,
        0,
        sizeof(get_analog_rate_limiter)
    );

    memset(
        &get_diagnostics_rate_limiter,
        0,
        sizeof(get_diagnostics_rate_limiter)
    );

    response_queue_head = 0U;
    response_queue_tail = 0U;
    response_queue_count = 0U;
    last_handled_bus_off_entries = 0U;

    if (!CanService_IsReady())
    {
        return false;
    }

    /*
     * The control lease is an internal dependency of the CAN protocol.
     * Protocol initialization always begins with no active remote owner.
     */
    CanControlLease_Init();

    protocol_ready = true;

    return true;
}

bool CanProtocol_HandleFrame(
    const CanFrame *frame
)
{
    CanFrame response;
    CanProtocolResult result;
    uint8_t duplicate_classification;

    if (frame == NULL)
    {
        return false;
    }

    /*
     * Extended frames and standard frames using another identifier do not
     * belong to this application protocol.
     */
    if ((frame->id_type !=
         CAN_ID_STANDARD) ||
        (frame->id !=
         CanAddressing_GetRequestId()))
    {
        return false;
    }

    CanProtocol_IncrementCounter(
        &protocol_diagnostics.received_requests
    );

    CanProtocol_CreateResponse(
        frame,
        CAN_PROTOCOL_RESULT_INTERNAL_ERROR,
        &response
    );

    if (!protocol_ready)
    {
        result =
            CAN_PROTOCOL_RESULT_NOT_READY;

        response.data[3] =
            (uint8_t)result;

        CanProtocol_FinalizeRequest(
            frame,
            &response,
            result,
            false
        );

        return true;
    }

    if (frame->data_length !=
        CAN_PROTOCOL_FRAME_LENGTH)
    {
        result =
            CAN_PROTOCOL_RESULT_INVALID_LENGTH;

        response.data[3] =
            (uint8_t)result;

        CanProtocol_FinalizeRequest(
            frame,
            &response,
            result,
            false
        );

        return true;
    }

    if (!CanProtocol_IsVersionSupported(
            frame->data[0]))
    {
        result =
            CAN_PROTOCOL_RESULT_INVALID_VERSION;

        response.data[3] =
            (uint8_t)result;

        CanProtocol_FinalizeRequest(
            frame,
            &response,
            result,
            false
        );

        return true;
    }

    if (frame->data[3] == 0U)
    {
        result =
            CAN_PROTOCOL_RESULT_INVALID_PARAMETER;

        response.data[3] =
            (uint8_t)result;

        CanProtocol_FinalizeRequest(
            frame,
            &response,
            result,
            false
        );

        return true;
    }

    /*
     * A state-changing request is not executed unless response capacity
     * exists. This avoids applying a command while silently losing its ACK.
     */
    if (!CanProtocol_ResponseQueueHasSpace())
    {
        CanProtocol_IncrementCounter(
            &protocol_diagnostics
                .response_transmit_failures
        );

        CanProtocol_IncrementCounter(
            &protocol_diagnostics.internal_errors
        );

        return true;
    }

    duplicate_classification =
        CanProtocol_ClassifyDuplicate(
            frame
        );

    if (duplicate_classification == 1U)
    {
        CanProtocol_IncrementCounter(
            &protocol_diagnostics
                .duplicate_requests
        );

        (void)CanProtocol_QueueResponse(
            &duplicate_cache.response
        );

        return true;
    }

    if (duplicate_classification == 2U)
    {
        result =
            CAN_PROTOCOL_RESULT_DUPLICATE_CONFLICT;

        response.data[3] =
            (uint8_t)result;

        CanProtocol_IncrementCounter(
            &protocol_diagnostics
                .duplicate_conflicts
        );

        CanProtocol_FinalizeRequest(
            frame,
            &response,
            result,
            false
        );

        return true;
    }

    result =
        CanProtocol_DispatchCommand(
            frame,
            &response
        );

    response.data[3] =
        (uint8_t)result;

    CanProtocol_FinalizeRequest(
        frame,
        &response,
        result,
        true
    );

    return true;
}

void CanProtocol_Process(void)
{
    CanControlLeaseSnapshot lease_snapshot;
    CanServiceDiagnostics service_diagnostics;

    if (!protocol_ready)
    {
        return;
    }

    /*
     * Update the lease before processing its expiration event.
     */
    CanControlLease_Process();

    if (CanControlLease_ConsumeExpirationEvent())
    {
        /*
         * Communication loss produces a local fail-safe shutdown even if
         * CAN transmission is unavailable.
         */
        if (!CanProtocol_EnterSafeStandby())
        {
            CanProtocol_IncrementCounter(
                &protocol_diagnostics.internal_errors
            );
        }

        CanProtocol_IncrementCounter(
            &protocol_diagnostics
                .communication_timeouts
        );
    }

    /*
     * A newly observed CAN bus-off event invalidates remote control locally.
     * The safe action does not wait for telemetry or CAN recovery.
     */
    if (CanService_GetDiagnostics(
            &service_diagnostics) &&
        (service_diagnostics.bus_off_entries !=
         last_handled_bus_off_entries))
    {
        last_handled_bus_off_entries =
            service_diagnostics.bus_off_entries;

        if (CanControlLease_GetSnapshot(
                &lease_snapshot) &&
            lease_snapshot.active &&
            !CanControlLease_ForceInvalidate())
        {
            CanProtocol_IncrementCounter(
                &protocol_diagnostics.internal_errors
            );
        }

        /*
         * Safe output and state enforcement is unconditional. A stale or
         * unavailable lease snapshot must never prevent local shutdown.
         */
        if (!CanProtocol_EnterSafeStandby())
        {
            CanProtocol_IncrementCounter(
                &protocol_diagnostics.internal_errors
            );
        }
    }

    if (response_queue_count == 0U)
    {
        return;
    }

    /*
     * Attempt to transmit at most one response per call. A temporary
     * mailbox failure leaves the response queued for a future retry.
     */
    if (!CanService_Send(
            &response_queue[
                response_queue_head
            ]))
    {
        CanProtocol_IncrementCounter(
            &protocol_diagnostics
                .response_transmit_failures
        );

        return;
    }

    memset(
        &response_queue[
            response_queue_head
        ],
        0,
        sizeof(
            response_queue[
                response_queue_head
            ]
        )
    );

    response_queue_head++;

    if (response_queue_head >=
        CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY)
    {
        response_queue_head = 0U;
    }

    response_queue_count--;
}

bool CanProtocol_IsReady(void)
{
    return protocol_ready;
}

bool CanProtocol_HasPendingResponses(void)
{
    return response_queue_count > 0U;
}

bool CanProtocol_GetDiagnostics(
    CanProtocolDiagnostics *diagnostics
)
{
    if (diagnostics == NULL)
    {
        return false;
    }

    *diagnostics =
        protocol_diagnostics;

    return true;
}
