/**
 * @file can_protocol.c
 * @brief Implements the application-level CAN control protocol.
 */

#include "can_protocol.h"

#include "analog_monitor.h"
#include "fault_manager.h"
#include "firmware_version.h"
#include "pwm_control.h"
#include "system_state_machine.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * @brief Number of responses retained by the bounded static queue.
 *
 * The queue prevents temporary CAN mailbox contention from immediately
 * discarding a command response. Dynamic allocation is intentionally
 * avoided.
 */
#define CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY  4U

/**
 * @brief Bit positions used in the GET_STATUS response.
 */
#define CAN_PROTOCOL_STATUS_PWM_READY         (1U << 0U)
#define CAN_PROTOCOL_STATUS_OUTPUT_PERMITTED  (1U << 1U)
#define CAN_PROTOCOL_STATUS_CONTROL_ACTIVE    (1U << 2U)
#define CAN_PROTOCOL_STATUS_ANALOG_VALID      (1U << 3U)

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
 * @brief Converts an internal system state to its stable protocol value.
 *
 * Internal enum values shall never be cast directly into CAN payloads.
 *
 * @param state Internal controller state.
 *
 * @return Stable protocol state code.
 */
static uint8_t CanProtocol_MapSystemState(
    SystemState state
)
{
    switch (state)
    {
        case SYSTEM_STATE_INITIALIZING:
            return CAN_PROTOCOL_STATE_INITIALIZING;

        case SYSTEM_STATE_STANDBY:
            return CAN_PROTOCOL_STATE_STANDBY;

        case SYSTEM_STATE_RUNNING:
            return CAN_PROTOCOL_STATE_RUNNING;

        case SYSTEM_STATE_FAULT:
            return CAN_PROTOCOL_STATE_FAULT;

        default:
            return CAN_PROTOCOL_STATE_UNKNOWN;
    }
}

/**
 * @brief Converts an internal fault identifier to its stable protocol value.
 *
 * @param fault Internal fault identifier.
 *
 * @return Stable protocol fault code.
 */
static uint8_t CanProtocol_MapFault(
    FaultId fault
)
{
    switch (fault)
    {
        case FAULT_NONE:
            return CAN_PROTOCOL_FAULT_NONE;

        case FAULT_DIAGNOSTIC_TEST:
            return CAN_PROTOCOL_FAULT_DIAGNOSTIC_TEST;

        case FAULT_SAFETY_INPUT:
            return CAN_PROTOCOL_FAULT_SAFETY_INPUT;

        case FAULT_ANALOG_UNDERVOLTAGE:
            return CAN_PROTOCOL_FAULT_ANALOG_UNDERVOLTAGE;

        case FAULT_ANALOG_OVERVOLTAGE:
            return CAN_PROTOCOL_FAULT_ANALOG_OVERVOLTAGE;

        default:
            return CAN_PROTOCOL_FAULT_INTERNAL_UNMAPPED;
    }
}

/**
 * @brief Checks whether a range of request bytes contains only zero.
 *
 * @param frame Request frame to inspect.
 * @param first_index First byte index to inspect.
 * @param last_index Last byte index to inspect, inclusive.
 *
 * @return true when all requested bytes are zero; otherwise false.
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
 * @brief Checks whether the received protocol version is supported.
 */
static bool CanProtocol_IsVersionSupported(
    uint8_t version
)
{
    return version ==
        CAN_PROTOCOL_VERSION;
}

/**
 * @brief Adds one response frame to the bounded transmit queue.
 */
static bool CanProtocol_QueueResponse(
    const CanFrame *frame
)
{
    if ((frame == NULL) ||
        (response_queue_count >=
         CAN_PROTOCOL_RESPONSE_QUEUE_CAPACITY))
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
        CAN_PROTOCOL_RESPONSE_ID;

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
 * @brief Finalizes one request by recording statistics and queuing response.
 */
static void CanProtocol_FinalizeRequest(
    const CanFrame *response,
    CanProtocolResult result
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

    (void)CanProtocol_QueueResponse(
        response
    );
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
 * @brief Builds the status flags returned by GET_STATUS.
 */
static uint8_t CanProtocol_GetStatusFlags(void)
{
    AnalogMonitorSnapshot analog_snapshot;
    uint8_t status_flags = 0U;

    if (PwmControl_IsReady())
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_PWM_READY;
    }

    if (PwmControl_IsReady() &&
        (SystemStateMachine_GetState() ==
         SYSTEM_STATE_RUNNING) &&
        !FaultManager_IsActive())
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_OUTPUT_PERMITTED;
    }

    /*
     * Remote-control ownership is not implemented until Phase 2, so the
     * CONTROL_ACTIVE bit intentionally remains clear.
     */
    (void)CAN_PROTOCOL_STATUS_CONTROL_ACTIVE;

    if (AnalogMonitor_GetSnapshot(
            &analog_snapshot) &&
        analog_snapshot.measurement_valid)
    {
        status_flags |=
            CAN_PROTOCOL_STATUS_ANALOG_VALID;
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

    response->data[5] =
        CanProtocol_MapSystemState(
            SystemStateMachine_GetState()
        );

    response->data[6] =
        CanProtocol_MapFault(
            FaultManager_GetActiveFault()
        );

    response->data[7] =
        CanProtocol_GetStatusFlags();

    return
        CAN_PROTOCOL_RESULT_OK;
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

        case CAN_PROTOCOL_COMMAND_GET_STATUS:
            return
                CanProtocol_HandleGetStatus(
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

    response_queue_head = 0U;
    response_queue_tail = 0U;
    response_queue_count = 0U;

    if (!CanService_IsReady())
    {
        return false;
    }

    protocol_ready = true;

    return true;
}

bool CanProtocol_HandleFrame(
    const CanFrame *frame
)
{
    CanFrame response;
    CanProtocolResult result;

    if (frame == NULL)
    {
        return false;
    }

    if ((frame->id_type !=
         CAN_ID_STANDARD) ||
        (frame->id !=
         CAN_PROTOCOL_REQUEST_ID))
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
            &response,
            result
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
            &response,
            result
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
            &response,
            result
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
            &response,
            result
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
        &response,
        result
    );

    return true;
}

void CanProtocol_Process(void)
{
    if (!protocol_ready ||
        (response_queue_count == 0U))
    {
        return;
    }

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
