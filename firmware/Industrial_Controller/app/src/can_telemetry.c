/**
 * @file can_telemetry.c
 * @brief Implements non-blocking CAN telemetry and best-effort fault events.
 */

#include "can_telemetry.h"

#include "analog_monitor.h"
#include "can_addressing.h"
#include "can_control_lease.h"
#include "can_loopback_diagnostic.h"
#include "can_protocol.h"
#include "can_protocol_definition.h"
#include "can_protocol_diagnostic.h"
#include "fault_history.h"
#include "fault_manager.h"
#include "pwm_control.h"
#include "reset_diagnostics.h"
#include "system_state_machine.h"

#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * @brief Maximum number of fault events retained in static memory.
 */
#define CAN_TELEMETRY_EVENT_QUEUE_CAPACITY  8U

/**
 * @brief Minimum delay between best-effort event retry attempts.
 */
#define CAN_TELEMETRY_EVENT_RETRY_MS        10U

/**
 * @brief Maximum send attempts before one event is dropped.
 */
#define CAN_TELEMETRY_EVENT_MAX_ATTEMPTS    3U

_Static_assert(
    CAN_PROTOCOL_FRAME_LENGTH == CAN_SERVICE_MAX_DATA_LENGTH,
    "Telemetry requires complete Classic CAN payloads"
);

_Static_assert(
    CAN_TELEMETRY_EVENT_QUEUE_CAPACITY <= UINT8_MAX,
    "Telemetry event queue index exceeds uint8_t"
);

/**
 * @brief One queued event frame and its bounded retry state.
 */
typedef struct
{
    CanFrame frame;
    uint8_t attempt_count;
    bool attempt_started;
    uint32_t last_attempt_tick_ms;
} CanTelemetryQueuedEvent;

/**
 * @brief Runtime telemetry state.
 */
static bool telemetry_ready = false;
static CanTelemetryDiagnostics telemetry_diagnostics;
static CanTelemetryConfiguration telemetry_configuration;

static uint32_t status_schedule_tick_ms = 0U;
static uint32_t analog_schedule_tick_ms = 0U;
static uint32_t diagnostic_schedule_tick_ms = 0U;

static uint32_t last_fault_history_sequence = 0U;
static uint32_t last_communication_timeout_count = 0U;
static uint32_t last_bus_off_entry_count = 0U;

static CanTelemetryQueuedEvent event_queue[
    CAN_TELEMETRY_EVENT_QUEUE_CAPACITY
];
static uint8_t event_queue_head = 0U;
static uint8_t event_queue_tail = 0U;
static uint8_t event_queue_count = 0U;

/**
 * @brief Increments a historical counter without allowing wraparound.
 */
static void CanTelemetry_IncrementCounter(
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
 * @brief Adds a bounded amount to a saturating historical counter.
 */
static void CanTelemetry_AddCounter(
    uint32_t *counter,
    uint32_t amount
)
{
    if (counter == NULL)
    {
        return;
    }

    if (amount > (UINT32_MAX - *counter))
    {
        *counter = UINT32_MAX;
    }
    else
    {
        *counter += amount;
    }
}

/**
 * @brief Writes one 16-bit value in protocol little-endian order.
 */
static void CanTelemetry_WriteUint16LittleEndian(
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

    *low_byte = (uint8_t)(value & 0xFFU);
    *high_byte = (uint8_t)((value >> 8U) & 0xFFU);
}

/**
 * @brief Saturates a 32-bit value to an unsigned 16-bit wire field.
 */
static uint16_t CanTelemetry_SaturateUint16(
    uint32_t value
)
{
    return value > UINT16_MAX ?
        UINT16_MAX :
        (uint16_t)value;
}

/**
 * @brief Saturates a 32-bit value to an unsigned 8-bit wire field.
 */
static uint8_t CanTelemetry_SaturateUint8(
    uint32_t value
)
{
    return value > UINT8_MAX ?
        UINT8_MAX :
        (uint8_t)value;
}

/**
 * @brief Initializes the common fields of a complete telemetry frame.
 */
static void CanTelemetry_CreateFrame(
    uint32_t identifier,
    CanFrame *frame
)
{
    if (frame == NULL)
    {
        return;
    }

    memset(frame, 0, sizeof(*frame));
    frame->id = identifier;
    frame->id_type = CAN_ID_STANDARD;
    frame->data_length = CAN_PROTOCOL_FRAME_LENGTH;
    frame->data[0] = CAN_PROTOCOL_VERSION;
}

/**
 * @brief Returns true when a wrapping 32-bit sequence is newer than baseline.
 */
static bool CanTelemetry_IsSequenceNewer(
    uint32_t sequence,
    uint32_t baseline
)
{
    const uint32_t distance = sequence - baseline;

    return
        (distance != 0U) &&
        (distance < 0x80000000UL);
}

/**
 * @brief Enqueues one already encoded fault-event frame.
 */
static bool CanTelemetry_QueueEventFrame(
    const CanFrame *frame
)
{
    CanTelemetryQueuedEvent *queue_entry;

    if ((frame == NULL) ||
        (event_queue_count >=
         CAN_TELEMETRY_EVENT_QUEUE_CAPACITY))
    {
        CanTelemetry_IncrementCounter(
            &telemetry_diagnostics.fault_events_dropped
        );

        return false;
    }

    queue_entry = &event_queue[event_queue_tail];
    memset(queue_entry, 0, sizeof(*queue_entry));
    queue_entry->frame = *frame;

    event_queue_tail++;
    if (event_queue_tail >=
        CAN_TELEMETRY_EVENT_QUEUE_CAPACITY)
    {
        event_queue_tail = 0U;
    }

    event_queue_count++;

    CanTelemetry_IncrementCounter(
        &telemetry_diagnostics.fault_events_enqueued
    );

    return true;
}

/**
 * @brief Encodes and enqueues one best-effort fault event.
 */
static bool CanTelemetry_QueueEvent(
    CanProtocolEventType event_type,
    uint8_t protocol_fault,
    SystemState state_after_event,
    uint32_t timestamp_ms
)
{
    CanFrame frame;

    CanTelemetry_CreateFrame(
        CanAddressing_GetFaultEventId(),
        &frame
    );

    frame.data[1] =
        telemetry_diagnostics.next_fault_event_sequence;

    frame.data[2] = (uint8_t)event_type;
    frame.data[3] = protocol_fault;
    frame.data[4] =
        CanProtocol_EncodeSystemState(
            state_after_event
        );

    frame.data[5] =
        (uint8_t)(timestamp_ms & 0xFFU);

    frame.data[6] =
        (uint8_t)((timestamp_ms >> 8U) & 0xFFU);

    frame.data[7] =
        (uint8_t)((timestamp_ms >> 16U) & 0xFFU);

    if (!CanTelemetry_QueueEventFrame(&frame))
    {
        return false;
    }

    telemetry_diagnostics.next_fault_event_sequence++;
    return true;
}

/**
 * @brief Removes the current event queue head.
 */
static void CanTelemetry_RemoveEventQueueHead(void)
{
    if (event_queue_count == 0U)
    {
        return;
    }

    memset(
        &event_queue[event_queue_head],
        0,
        sizeof(event_queue[event_queue_head])
    );

    event_queue_head++;
    if (event_queue_head >=
        CAN_TELEMETRY_EVENT_QUEUE_CAPACITY)
    {
        event_queue_head = 0U;
    }

    event_queue_count--;
}

/**
 * @brief Collects unseen activation and clear records from FaultHistory.
 */
static void CanTelemetry_CollectFaultHistory(void)
{
    const size_t record_count =
        FaultHistory_GetCount();
    size_t index;

    for (index = 0U;
         (index < record_count) &&
         (index < FAULT_HISTORY_CAPACITY);
         index++)
    {
        FaultHistoryRecord record;
        CanProtocolEventType event_type;

        if (!FaultHistory_GetRecord(index, &record) ||
            !CanTelemetry_IsSequenceNewer(
                record.sequence,
                last_fault_history_sequence))
        {
            continue;
        }

        event_type =
            record.event_type ==
                    FAULT_HISTORY_EVENT_ACTIVATED ?
                CAN_PROTOCOL_EVENT_FAULT_ACTIVATED :
                CAN_PROTOCOL_EVENT_FAULT_CLEARED;

        (void)CanTelemetry_QueueEvent(
            event_type,
            CanProtocol_EncodeFault(record.fault),
            record.state_after_event,
            record.timestamp_ms
        );

        /*
         * Advancing the baseline after a queue overflow makes the drop
         * explicit and prevents an unbounded retry loop over old history.
         */
        last_fault_history_sequence = record.sequence;
    }
}

/**
 * @brief Collects newly observed communication timeout events.
 */
static void CanTelemetry_CollectCommunicationTimeouts(void)
{
    CanProtocolDiagnostics protocol_diagnostics;
    uint32_t new_timeout_count;
    uint32_t queue_space;
    uint32_t events_to_queue;
    uint32_t index;

    if (!CanProtocol_GetDiagnostics(
            &protocol_diagnostics) ||
        (protocol_diagnostics.communication_timeouts ==
         last_communication_timeout_count))
    {
        return;
    }

    new_timeout_count =
        protocol_diagnostics.communication_timeouts -
        last_communication_timeout_count;

    queue_space =
        CAN_TELEMETRY_EVENT_QUEUE_CAPACITY -
        event_queue_count;

    events_to_queue =
        new_timeout_count < queue_space ?
            new_timeout_count :
            queue_space;

    for (index = 0U;
         index < events_to_queue;
         index++)
    {
        (void)CanTelemetry_QueueEvent(
            CAN_PROTOCOL_EVENT_COMMUNICATION_TIMEOUT,
            CAN_PROTOCOL_FAULT_COMMUNICATION_TIMEOUT,
            SystemStateMachine_GetState(),
            HAL_GetTick()
        );
    }

    if (new_timeout_count > events_to_queue)
    {
        CanTelemetry_AddCounter(
            &telemetry_diagnostics.fault_events_dropped,
            new_timeout_count - events_to_queue
        );
    }

    last_communication_timeout_count =
        protocol_diagnostics.communication_timeouts;
}

/**
 * @brief Collects newly observed CAN bus-off entries.
 */
static void CanTelemetry_CollectBusOffEvents(void)
{
    CanServiceDiagnostics service_diagnostics;
    uint32_t new_entry_count;
    uint32_t queue_space;
    uint32_t events_to_queue;
    uint32_t index;

    if (!CanService_GetDiagnostics(
            &service_diagnostics) ||
        (service_diagnostics.bus_off_entries ==
         last_bus_off_entry_count))
    {
        return;
    }

    new_entry_count =
        service_diagnostics.bus_off_entries -
        last_bus_off_entry_count;

    queue_space =
        CAN_TELEMETRY_EVENT_QUEUE_CAPACITY -
        event_queue_count;

    events_to_queue =
        new_entry_count < queue_space ?
            new_entry_count :
            queue_space;

    for (index = 0U;
         index < events_to_queue;
         index++)
    {
        (void)CanTelemetry_QueueEvent(
            CAN_PROTOCOL_EVENT_CAN_BUS_OFF,
            CAN_PROTOCOL_FAULT_CAN_BUS_OFF,
            SystemStateMachine_GetState(),
            HAL_GetTick()
        );
    }

    if (new_entry_count > events_to_queue)
    {
        CanTelemetry_AddCounter(
            &telemetry_diagnostics.fault_events_dropped,
            new_entry_count - events_to_queue
        );
    }

    last_bus_off_entry_count =
        service_diagnostics.bus_off_entries;
}

/**
 * @brief Builds the next periodic status frame.
 */
static void CanTelemetry_BuildStatusFrame(
    CanFrame *frame
)
{
    CanControlLeaseSnapshot lease_snapshot;
    uint32_t lease_units = 0U;

    CanTelemetry_CreateFrame(
        CanAddressing_GetStatusId(),
        frame
    );

    frame->data[1] =
        telemetry_diagnostics.status_rolling_counter;

    frame->data[2] =
        CanProtocol_EncodeSystemState(
            SystemStateMachine_GetState()
        );

    frame->data[3] =
        CanProtocol_EncodeFault(
            FaultManager_GetActiveFault()
        );

    frame->data[4] =
        PwmControl_GetRequestedDutyPercent();

    frame->data[5] =
        PwmControl_GetAppliedDutyPercent();

    frame->data[6] =
        CanProtocol_GetStatusFlags();

    if (CanControlLease_GetSnapshot(
            &lease_snapshot) &&
        lease_snapshot.active &&
        (lease_snapshot.remaining_duration_ms > 0U))
    {
        lease_units =
            ((uint32_t)lease_snapshot.remaining_duration_ms + 9U) /
            10U;
    }

    frame->data[7] =
        CanTelemetry_SaturateUint8(lease_units);
}

/**
 * @brief Builds the next periodic analog frame.
 */
static bool CanTelemetry_BuildAnalogFrame(
    CanFrame *frame
)
{
    AnalogMonitorSnapshot analog_snapshot;

    if (!AnalogMonitor_GetSnapshot(
            &analog_snapshot))
    {
        return false;
    }

    CanTelemetry_CreateFrame(
        CanAddressing_GetAnalogId(),
        frame
    );

    frame->data[1] =
        telemetry_diagnostics.analog_rolling_counter;

    CanTelemetry_WriteUint16LittleEndian(
        analog_snapshot.filtered_raw,
        &frame->data[2],
        &frame->data[3]
    );

    CanTelemetry_WriteUint16LittleEndian(
        CanTelemetry_SaturateUint16(
            analog_snapshot.voltage_mv
        ),
        &frame->data[4],
        &frame->data[5]
    );

    frame->data[6] =
        CanProtocol_EncodeAnalogRange(
            &analog_snapshot
        );

    frame->data[7] =
        CanProtocol_EncodeAnalogQuality(
            &analog_snapshot
        );

    return true;
}

/**
 * @brief Builds the next periodic diagnostic frame.
 */
static bool CanTelemetry_BuildDiagnosticFrame(
    CanFrame *frame
)
{
    CanControlLeaseSnapshot lease_snapshot;
    CanProtocolDiagnostics protocol_diagnostics;
    CanServiceDiagnostics service_diagnostics;
    uint8_t flags = 0U;

    if (!CanProtocol_GetDiagnostics(
            &protocol_diagnostics) ||
        !CanService_GetDiagnostics(
            &service_diagnostics) ||
        !CanControlLease_GetSnapshot(
            &lease_snapshot))
    {
        return false;
    }

    CanTelemetry_CreateFrame(
        CanAddressing_GetDiagnosticId(),
        frame
    );

    frame->data[1] =
        telemetry_diagnostics.diagnostic_rolling_counter;

    frame->data[2] =
        service_diagnostics.receive_error_counter;

    frame->data[3] =
        service_diagnostics.transmit_error_counter;

    CanTelemetry_WriteUint16LittleEndian(
        CanTelemetry_SaturateUint16(
            protocol_diagnostics.rejected_requests
        ),
        &frame->data[4],
        &frame->data[5]
    );

    frame->data[6] =
        CanTelemetry_SaturateUint8(
            protocol_diagnostics.duplicate_requests
        );

    if (service_diagnostics.ready)
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_CAN_READY;
    }

    if (CanProtocol_IsReady())
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_PROTOCOL_READY;
    }

    if (lease_snapshot.active)
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_CONTROL_ACTIVE;
    }

    if (protocol_diagnostics.communication_timeouts > 0U)
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_TIMEOUT_OCCURRED;
    }

    if (protocol_diagnostics.response_transmit_failures > 0U)
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_RESPONSE_TX_FAILED;
    }

    if (protocol_diagnostics.rejected_requests > 0U)
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_INVALID_REQUEST;
    }

    if (protocol_diagnostics.duplicate_conflicts > 0U)
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_DUPLICATE_CONFLICT;
    }

    if (protocol_diagnostics.internal_errors > 0U)
    {
        flags |= CAN_PROTOCOL_DIAGNOSTIC_INTERNAL_ERROR;
    }

    frame->data[7] = flags;
    return true;
}

/**
 * @brief Attempts to transmit the event queue head when its retry is due.
 */
static bool CanTelemetry_ProcessEventQueue(
    uint32_t current_tick_ms
)
{
    CanTelemetryQueuedEvent *queue_entry;

    if (event_queue_count == 0U)
    {
        return false;
    }

    queue_entry = &event_queue[event_queue_head];

    if (queue_entry->attempt_started &&
        ((uint32_t)(
            current_tick_ms -
            queue_entry->last_attempt_tick_ms
        ) < CAN_TELEMETRY_EVENT_RETRY_MS))
    {
        return true;
    }

    queue_entry->attempt_started = true;
    queue_entry->last_attempt_tick_ms =
        current_tick_ms;

    if (CanService_Send(&queue_entry->frame))
    {
        CanTelemetry_IncrementCounter(
            &telemetry_diagnostics.fault_events_sent
        );

        CanTelemetry_RemoveEventQueueHead();
        return true;
    }

    queue_entry->attempt_count++;

    CanTelemetry_IncrementCounter(
        &telemetry_diagnostics.fault_event_retries
    );

    if (queue_entry->attempt_count >=
        CAN_TELEMETRY_EVENT_MAX_ATTEMPTS)
    {
        CanTelemetry_IncrementCounter(
            &telemetry_diagnostics.fault_events_dropped
        );

        CanTelemetry_RemoveEventQueueHead();
    }

    return true;
}

/**
 * @brief Pauses telemetry transmission during explicit CAN diagnostics.
 */
static bool CanTelemetry_IsDiagnosticPending(void)
{
    return
        CanLoopbackDiagnostic_IsPending() ||
        CanProtocolDiagnostic_IsPending();
}

bool CanTelemetry_InitWithConfiguration(
    const CanTelemetryConfiguration *configuration
)
{
    CanProtocolDiagnostics protocol_diagnostics;
    CanServiceDiagnostics service_diagnostics;
    const size_t history_count =
        FaultHistory_GetCount();
    const uint32_t current_tick_ms =
        HAL_GetTick();

    telemetry_ready = false;

    memset(
        &telemetry_diagnostics,
        0,
        sizeof(telemetry_diagnostics)
    );

    memset(event_queue, 0, sizeof(event_queue));
    event_queue_head = 0U;
    event_queue_tail = 0U;
    event_queue_count = 0U;

    status_schedule_tick_ms = current_tick_ms;
    analog_schedule_tick_ms = current_tick_ms;
    diagnostic_schedule_tick_ms = current_tick_ms;

    last_fault_history_sequence = 0U;
    last_communication_timeout_count = 0U;
    last_bus_off_entry_count = 0U;

    if ((configuration == NULL) ||
        (configuration->status_period_ms <
            CAN_TELEMETRY_STATUS_PERIOD_MIN_MS) ||
        (configuration->status_period_ms >
            CAN_TELEMETRY_STATUS_PERIOD_MAX_MS) ||
        (configuration->analog_period_ms <
            CAN_TELEMETRY_ANALOG_PERIOD_MIN_MS) ||
        (configuration->analog_period_ms >
            CAN_TELEMETRY_ANALOG_PERIOD_MAX_MS) ||
        (configuration->diagnostic_period_ms <
            CAN_TELEMETRY_DIAGNOSTIC_PERIOD_MIN_MS) ||
        (configuration->diagnostic_period_ms >
            CAN_TELEMETRY_DIAGNOSTIC_PERIOD_MAX_MS))
    {
        return false;
    }

    telemetry_configuration = *configuration;
    telemetry_diagnostics.status_period_ms =
        configuration->status_period_ms;
    telemetry_diagnostics.analog_period_ms =
        configuration->analog_period_ms;
    telemetry_diagnostics.diagnostic_period_ms =
        configuration->diagnostic_period_ms;

    if (!CanService_IsReady() ||
        !CanProtocol_IsReady() ||
        !CanProtocol_GetDiagnostics(
            &protocol_diagnostics) ||
        !CanService_GetDiagnostics(
            &service_diagnostics))
    {
        return false;
    }

    if (history_count > 0U)
    {
        FaultHistoryRecord newest_record;

        if (!FaultHistory_GetRecord(
                history_count - 1U,
                &newest_record))
        {
            return false;
        }

        last_fault_history_sequence =
            newest_record.sequence;
    }

    last_communication_timeout_count =
        protocol_diagnostics.communication_timeouts;

    last_bus_off_entry_count =
        service_diagnostics.bus_off_entries;

    telemetry_ready = true;
    telemetry_diagnostics.initialized = true;

    if (ResetDiagnostics_GetCause() ==
        RESET_CAUSE_INDEPENDENT_WATCHDOG)
    {
        (void)CanTelemetry_QueueEvent(
            CAN_PROTOCOL_EVENT_WATCHDOG_RESET,
            CAN_PROTOCOL_FAULT_WATCHDOG_RESET,
            SystemStateMachine_GetState(),
            current_tick_ms
        );
    }

    return true;
}

bool CanTelemetry_Init(void)
{
    const CanTelemetryConfiguration configuration =
    {
        .status_period_ms = CAN_PROTOCOL_STATUS_PERIOD_MS,
        .analog_period_ms = CAN_PROTOCOL_ANALOG_PERIOD_MS,
        .diagnostic_period_ms = CAN_PROTOCOL_DIAGNOSTIC_PERIOD_MS
    };

    return CanTelemetry_InitWithConfiguration(&configuration);
}

void CanTelemetry_Process(void)
{
    CanFrame frame;
    uint32_t current_tick_ms;

    if (!telemetry_ready)
    {
        return;
    }

    CanTelemetry_CollectFaultHistory();
    CanTelemetry_CollectCommunicationTimeouts();
    CanTelemetry_CollectBusOffEvents();

    current_tick_ms = HAL_GetTick();

    if (CanTelemetry_IsDiagnosticPending())
    {
        status_schedule_tick_ms = current_tick_ms;
        analog_schedule_tick_ms = current_tick_ms;
        diagnostic_schedule_tick_ms = current_tick_ms;
        return;
    }

    if (CanProtocol_HasPendingResponses())
    {
        return;
    }

    if (CanTelemetry_ProcessEventQueue(
            current_tick_ms))
    {
        return;
    }

    if ((uint32_t)(
            current_tick_ms -
            status_schedule_tick_ms
        ) >= telemetry_configuration.status_period_ms)
    {
        status_schedule_tick_ms = current_tick_ms;
        CanTelemetry_BuildStatusFrame(&frame);

        if (CanService_Send(&frame))
        {
            CanTelemetry_IncrementCounter(
                &telemetry_diagnostics.status_frames_sent
            );

            telemetry_diagnostics.status_rolling_counter++;
        }
        else
        {
            CanTelemetry_IncrementCounter(
                &telemetry_diagnostics.status_frames_skipped
            );
        }

        return;
    }

    if ((uint32_t)(
            current_tick_ms -
            analog_schedule_tick_ms
        ) >= telemetry_configuration.analog_period_ms)
    {
        analog_schedule_tick_ms = current_tick_ms;

        if (CanTelemetry_BuildAnalogFrame(&frame) &&
            CanService_Send(&frame))
        {
            CanTelemetry_IncrementCounter(
                &telemetry_diagnostics.analog_frames_sent
            );

            telemetry_diagnostics.analog_rolling_counter++;
        }
        else
        {
            CanTelemetry_IncrementCounter(
                &telemetry_diagnostics.analog_frames_skipped
            );
        }

        return;
    }

    if ((uint32_t)(
            current_tick_ms -
            diagnostic_schedule_tick_ms
        ) >= telemetry_configuration.diagnostic_period_ms)
    {
        diagnostic_schedule_tick_ms = current_tick_ms;

        if (CanTelemetry_BuildDiagnosticFrame(&frame) &&
            CanService_Send(&frame))
        {
            CanTelemetry_IncrementCounter(
                &telemetry_diagnostics.diagnostic_frames_sent
            );

            telemetry_diagnostics.diagnostic_rolling_counter++;
        }
        else
        {
            CanTelemetry_IncrementCounter(
                &telemetry_diagnostics.diagnostic_frames_skipped
            );
        }
    }
}

bool CanTelemetry_HandleFrame(
    const CanFrame *frame
)
{
    CanFrame *last_frame = NULL;
    uint32_t *received_counter = NULL;

    if ((frame == NULL) ||
        (frame->id_type != CAN_ID_STANDARD))
    {
        return false;
    }

    if (frame->id == CanAddressing_GetStatusId())
    {
        last_frame = &telemetry_diagnostics.last_status_frame;
        received_counter =
            &telemetry_diagnostics.status_frames_received;
    }
    else if (frame->id == CanAddressing_GetAnalogId())
    {
        last_frame = &telemetry_diagnostics.last_analog_frame;
        received_counter =
            &telemetry_diagnostics.analog_frames_received;
    }
    else if (frame->id == CanAddressing_GetFaultEventId())
    {
        last_frame = &telemetry_diagnostics.last_fault_event_frame;
        received_counter =
            &telemetry_diagnostics.fault_events_received;
    }
    else if (frame->id == CanAddressing_GetDiagnosticId())
    {
        last_frame = &telemetry_diagnostics.last_diagnostic_frame;
        received_counter =
            &telemetry_diagnostics.diagnostic_frames_received;
    }
    else
    {
        return false;
    }

    if (!telemetry_ready ||
        (frame->data_length !=
         CAN_PROTOCOL_FRAME_LENGTH) ||
        (frame->data[0] !=
         CAN_PROTOCOL_VERSION))
    {
        CanTelemetry_IncrementCounter(
            &telemetry_diagnostics.malformed_frames_received
        );

        return true;
    }

    *last_frame = *frame;
    CanTelemetry_IncrementCounter(received_counter);
    return true;
}

bool CanTelemetry_IsReady(void)
{
    return telemetry_ready;
}

bool CanTelemetry_GetDiagnostics(
    CanTelemetryDiagnostics *diagnostics
)
{
    if (diagnostics == NULL)
    {
        return false;
    }

    telemetry_diagnostics.fault_event_queue_depth =
        event_queue_count;

    *diagnostics = telemetry_diagnostics;
    return true;
}
