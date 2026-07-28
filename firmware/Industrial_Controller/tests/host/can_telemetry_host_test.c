/**
 * @file can_telemetry_host_test.c
 * @brief Host-unit coverage for bounded CAN telemetry behavior.
 */

#include "can_telemetry.h"

#include "analog_monitor.h"
#include "can_addressing.h"
#include "can_control_lease.h"
#include "can_loopback_diagnostic.h"
#include "can_protocol.h"
#include "can_protocol_diagnostic.h"
#include "fault_history.h"
#include "fault_manager.h"
#include "pwm_control.h"
#include "reset_diagnostics.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_SENT_FRAME_CAPACITY  512U

static uint32_t host_tick_ms;
static bool host_service_ready;
static bool host_protocol_ready;
static bool host_send_succeeds;
static bool host_protocol_response_pending;
static bool host_raw_diagnostic_pending;
static bool host_protocol_diagnostic_pending;

static SystemState host_system_state;
static FaultId host_fault;
static uint8_t host_pwm_requested;
static uint8_t host_pwm_applied;
static uint8_t host_status_flags;
static ResetCause host_reset_cause;

static AnalogMonitorSnapshot host_analog_snapshot;
static CanControlLeaseSnapshot host_lease_snapshot;
static CanProtocolDiagnostics host_protocol_diagnostics;
static CanServiceDiagnostics host_service_diagnostics;

static FaultHistoryRecord host_fault_history[FAULT_HISTORY_CAPACITY];
static size_t host_fault_history_count;

static CanFrame host_sent_frames[HOST_SENT_FRAME_CAPACITY];
static uint32_t host_send_attempt_count;
static uint32_t host_sent_frame_count;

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
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

uint32_t HAL_GetTick(void)
{
    return host_tick_ms;
}

bool CanService_IsReady(void)
{
    return host_service_ready;
}

bool CanService_Send(const CanFrame *frame)
{
    host_send_attempt_count++;

    if (!host_send_succeeds ||
        (frame == NULL))
    {
        return false;
    }

    if (host_sent_frame_count <
        HOST_SENT_FRAME_CAPACITY)
    {
        host_sent_frames[host_sent_frame_count] = *frame;
        host_sent_frame_count++;
    }

    return true;
}

bool CanService_GetDiagnostics(
    CanServiceDiagnostics *diagnostics
)
{
    if (diagnostics == NULL)
    {
        return false;
    }

    *diagnostics = host_service_diagnostics;
    diagnostics->ready = host_service_ready;
    return true;
}

bool CanProtocol_IsReady(void)
{
    return host_protocol_ready;
}

bool CanProtocol_HasPendingResponses(void)
{
    return host_protocol_response_pending;
}

bool CanProtocol_GetDiagnostics(
    CanProtocolDiagnostics *diagnostics
)
{
    if (diagnostics == NULL)
    {
        return false;
    }

    *diagnostics = host_protocol_diagnostics;
    return true;
}

uint8_t CanProtocol_EncodeSystemState(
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

uint8_t CanProtocol_EncodeFault(FaultId fault)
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
        case FAULT_OUTPUT_CONTROL:
            return CAN_PROTOCOL_FAULT_INTERNAL_MONITOR;
        case FAULT_ANALOG_MEASUREMENT_INVALID:
            return CAN_PROTOCOL_FAULT_INTERNAL_MONITOR;
        default:
            return CAN_PROTOCOL_FAULT_INTERNAL_UNMAPPED;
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

    if (snapshot->range_status == ANALOG_RANGE_NORMAL)
    {
        return CAN_PROTOCOL_ANALOG_RANGE_NORMAL;
    }

    if (snapshot->range_status == ANALOG_RANGE_UNDERVOLTAGE)
    {
        return CAN_PROTOCOL_ANALOG_RANGE_UNDER;
    }

    if (snapshot->range_status == ANALOG_RANGE_OVERVOLTAGE)
    {
        return CAN_PROTOCOL_ANALOG_RANGE_OVER;
    }

    return CAN_PROTOCOL_ANALOG_RANGE_UNKNOWN;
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

    if (snapshot->measurement_valid)
    {
        quality |=
            CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID |
            CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED;
    }

    if (snapshot->range_status == ANALOG_RANGE_UNDERVOLTAGE)
    {
        quality |= CAN_PROTOCOL_ANALOG_UNDER_RANGE;
    }
    else if (snapshot->range_status == ANALOG_RANGE_OVERVOLTAGE)
    {
        quality |= CAN_PROTOCOL_ANALOG_OVER_RANGE;
    }

    return quality;
}

uint8_t CanProtocol_GetStatusFlags(void)
{
    return host_status_flags;
}

bool CanLoopbackDiagnostic_IsPending(void)
{
    return host_raw_diagnostic_pending;
}

bool CanProtocolDiagnostic_IsPending(void)
{
    return host_protocol_diagnostic_pending;
}

size_t FaultHistory_GetCount(void)
{
    return host_fault_history_count;
}

bool FaultHistory_GetRecord(
    size_t index,
    FaultHistoryRecord *record
)
{
    if ((record == NULL) ||
        (index >= host_fault_history_count))
    {
        return false;
    }

    *record = host_fault_history[index];
    return true;
}

SystemState SystemStateMachine_GetState(void)
{
    return host_system_state;
}

FaultId FaultManager_GetActiveFault(void)
{
    return host_fault;
}

uint8_t PwmControl_GetRequestedDutyPercent(void)
{
    return host_pwm_requested;
}

uint8_t PwmControl_GetAppliedDutyPercent(void)
{
    return host_pwm_applied;
}

bool AnalogMonitor_GetSnapshot(
    AnalogMonitorSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = host_analog_snapshot;
    return true;
}

bool CanControlLease_GetSnapshot(
    CanControlLeaseSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = host_lease_snapshot;
    return true;
}

ResetCause ResetDiagnostics_GetCause(void)
{
    return host_reset_cause;
}

static void HostResetFakes(
    uint32_t initial_tick_ms
)
{
    HOST_EXPECT(CanAddressing_Init(CAN_PROTOCOL_NODE_ID));
    host_tick_ms = initial_tick_ms;
    host_service_ready = true;
    host_protocol_ready = true;
    host_send_succeeds = true;
    host_protocol_response_pending = false;
    host_raw_diagnostic_pending = false;
    host_protocol_diagnostic_pending = false;

    host_system_state = SYSTEM_STATE_STANDBY;
    host_fault = FAULT_NONE;
    host_pwm_requested = 0U;
    host_pwm_applied = 0U;
    host_status_flags =
        CAN_PROTOCOL_STATUS_PWM_READY |
        CAN_PROTOCOL_STATUS_ANALOG_VALID;
    host_reset_cause = RESET_CAUSE_PIN;

    memset(&host_analog_snapshot, 0, sizeof(host_analog_snapshot));
    host_analog_snapshot.filtered_raw = 0x1234U;
    host_analog_snapshot.voltage_mv = 2500U;
    host_analog_snapshot.range_status = ANALOG_RANGE_NORMAL;
    host_analog_snapshot.measurement_valid = true;

    memset(&host_lease_snapshot, 0, sizeof(host_lease_snapshot));
    host_lease_snapshot.initialized = true;

    memset(
        &host_protocol_diagnostics,
        0,
        sizeof(host_protocol_diagnostics)
    );

    memset(
        &host_service_diagnostics,
        0,
        sizeof(host_service_diagnostics)
    );
    host_service_diagnostics.ready = true;

    memset(host_fault_history, 0, sizeof(host_fault_history));
    host_fault_history_count = 0U;

    memset(host_sent_frames, 0, sizeof(host_sent_frames));
    host_send_attempt_count = 0U;
    host_sent_frame_count = 0U;
}

static const CanFrame *HostFindLastFrame(
    uint32_t identifier
)
{
    uint32_t index = host_sent_frame_count;

    while (index > 0U)
    {
        index--;

        if (host_sent_frames[index].id == identifier)
        {
            return &host_sent_frames[index];
        }
    }

    return NULL;
}

static void TestInitializationAndStatusSchedule(void)
{
    const CanFrame *frame;

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());
    HOST_EXPECT(CanTelemetry_IsReady());

    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);

    host_tick_ms = 99U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);

    host_tick_ms = 100U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 1U);
    HOST_EXPECT(host_sent_frame_count == 1U);

    frame = HostFindLastFrame(CAN_PROTOCOL_STATUS_ID);
    HOST_EXPECT(frame != NULL);
    HOST_EXPECT(frame->data_length == CAN_PROTOCOL_FRAME_LENGTH);
    HOST_EXPECT(frame->data[0] == CAN_PROTOCOL_VERSION);
    HOST_EXPECT(frame->data[1] == 0U);
    HOST_EXPECT(frame->data[2] == CAN_PROTOCOL_STATE_STANDBY);
    HOST_EXPECT(frame->data[3] == CAN_PROTOCOL_FAULT_NONE);
    HOST_EXPECT(frame->data[4] == 0U);
    HOST_EXPECT(frame->data[5] == 0U);
    HOST_EXPECT(frame->data[6] == host_status_flags);
    HOST_EXPECT(frame->data[7] == 0U);
}

static void TestDependencyFailure(void)
{
    HostResetFakes(0U);
    host_protocol_ready = false;

    HOST_EXPECT(!CanTelemetry_Init());
    HOST_EXPECT(!CanTelemetry_IsReady());

    host_tick_ms = 1000U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);
}

static void TestLeaseEncoding(void)
{
    const CanFrame *frame;

    HostResetFakes(0U);
    host_lease_snapshot.active = true;
    host_lease_snapshot.remaining_duration_ms = 1U;
    HOST_EXPECT(CanTelemetry_Init());

    host_tick_ms = 100U;
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_STATUS_ID);
    HOST_EXPECT(frame != NULL);
    HOST_EXPECT(frame->data[7] == 1U);

    host_lease_snapshot.remaining_duration_ms = 10U;
    host_tick_ms = 200U;
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_STATUS_ID);
    HOST_EXPECT(frame->data[7] == 1U);

    host_lease_snapshot.remaining_duration_ms = 2541U;
    host_tick_ms = 300U;
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_STATUS_ID);
    HOST_EXPECT(frame->data[7] == 255U);

    host_lease_snapshot.remaining_duration_ms = 5000U;
    host_tick_ms = 400U;
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_STATUS_ID);
    HOST_EXPECT(frame->data[7] == 255U);
}

static void TestAnalogRangeStates(void)
{
    const CanFrame *frame;

    HostResetFakes(0U);
    host_analog_snapshot.measurement_valid = false;
    host_analog_snapshot.range_status = ANALOG_RANGE_INITIALIZING;
    HOST_EXPECT(CanTelemetry_Init());
    host_tick_ms = 500U;
    CanTelemetry_Process();
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_ANALOG_ID);
    HOST_EXPECT(frame != NULL);
    HOST_EXPECT(
        frame->data[6] ==
        CAN_PROTOCOL_ANALOG_RANGE_NOT_VALID
    );
    HOST_EXPECT(frame->data[7] == 0U);

    HostResetFakes(0U);
    host_analog_snapshot.range_status = ANALOG_RANGE_UNDERVOLTAGE;
    HOST_EXPECT(CanTelemetry_Init());
    host_tick_ms = 500U;
    CanTelemetry_Process();
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_ANALOG_ID);
    HOST_EXPECT(frame->data[6] == CAN_PROTOCOL_ANALOG_RANGE_UNDER);
    HOST_EXPECT(
        frame->data[7] ==
        (CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID |
         CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED |
         CAN_PROTOCOL_ANALOG_UNDER_RANGE)
    );

    HostResetFakes(0U);
    host_analog_snapshot.range_status = ANALOG_RANGE_OVERVOLTAGE;
    HOST_EXPECT(CanTelemetry_Init());
    host_tick_ms = 500U;
    CanTelemetry_Process();
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_ANALOG_ID);
    HOST_EXPECT(frame->data[6] == CAN_PROTOCOL_ANALOG_RANGE_OVER);
    HOST_EXPECT(
        frame->data[7] ==
        (CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID |
         CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED |
         CAN_PROTOCOL_ANALOG_OVER_RANGE)
    );
}

static void TestAnalogAndDiagnosticPayloads(void)
{
    const CanFrame *analog_frame;
    const CanFrame *diagnostic_frame;

    HostResetFakes(0U);
    host_protocol_diagnostics.rejected_requests = 70000U;
    host_protocol_diagnostics.duplicate_requests = 300U;
    host_protocol_diagnostics.communication_timeouts = 1U;
    host_protocol_diagnostics.response_transmit_failures = 1U;
    host_protocol_diagnostics.duplicate_conflicts = 1U;
    host_protocol_diagnostics.internal_errors = 1U;
    host_service_diagnostics.receive_error_counter = 4U;
    host_service_diagnostics.transmit_error_counter = 5U;
    HOST_EXPECT(CanTelemetry_Init());

    host_tick_ms = 500U;
    CanTelemetry_Process();
    CanTelemetry_Process();

    analog_frame = HostFindLastFrame(CAN_PROTOCOL_ANALOG_ID);
    HOST_EXPECT(analog_frame != NULL);
    HOST_EXPECT(analog_frame->data[2] == 0x34U);
    HOST_EXPECT(analog_frame->data[3] == 0x12U);
    HOST_EXPECT(analog_frame->data[4] == 0xC4U);
    HOST_EXPECT(analog_frame->data[5] == 0x09U);
    HOST_EXPECT(analog_frame->data[6] == CAN_PROTOCOL_ANALOG_RANGE_NORMAL);
    HOST_EXPECT(
        analog_frame->data[7] ==
        (CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID |
         CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED)
    );

    host_tick_ms = 1000U;
    const uint32_t frames_before = host_sent_frame_count;
    CanTelemetry_Process();
    CanTelemetry_Process();
    CanTelemetry_Process();

    HOST_EXPECT(host_sent_frame_count == frames_before + 3U);
    HOST_EXPECT(
        host_sent_frames[frames_before].id ==
        CAN_PROTOCOL_STATUS_ID
    );
    HOST_EXPECT(
        host_sent_frames[frames_before + 1U].id ==
        CAN_PROTOCOL_ANALOG_ID
    );
    HOST_EXPECT(
        host_sent_frames[frames_before + 2U].id ==
        CAN_PROTOCOL_DIAGNOSTIC_ID
    );

    diagnostic_frame =
        HostFindLastFrame(CAN_PROTOCOL_DIAGNOSTIC_ID);
    HOST_EXPECT(diagnostic_frame != NULL);
    HOST_EXPECT(diagnostic_frame->data[2] == 4U);
    HOST_EXPECT(diagnostic_frame->data[3] == 5U);
    HOST_EXPECT(diagnostic_frame->data[4] == 0xFFU);
    HOST_EXPECT(diagnostic_frame->data[5] == 0xFFU);
    HOST_EXPECT(diagnostic_frame->data[6] == 0xFFU);
    HOST_EXPECT(diagnostic_frame->data[7] == 0xFBU);
}

static void TestRollingCounterWrap(void)
{
    CanTelemetryDiagnostics snapshot;
    uint32_t index;

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());

    for (index = 1U; index <= 256U; index++)
    {
        host_tick_ms = index * CAN_PROTOCOL_STATUS_PERIOD_MS;
        CanTelemetry_Process();
    }

    HOST_EXPECT(CanTelemetry_GetDiagnostics(&snapshot));
    HOST_EXPECT(snapshot.status_frames_sent == 256U);
    HOST_EXPECT(snapshot.status_rolling_counter == 0U);
    HOST_EXPECT(host_sent_frames[255].data[1] == 255U);
}

static void TestPrioritiesAndPause(void)
{
    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());

    host_protocol_response_pending = true;
    host_tick_ms = 100U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);

    host_protocol_response_pending = false;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 1U);

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());
    host_raw_diagnostic_pending = true;
    host_tick_ms = 100U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);

    host_raw_diagnostic_pending = false;
    host_tick_ms = 199U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);

    host_tick_ms = 200U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 1U);
}

static void TestTickWraparound(void)
{
    HostResetFakes(UINT32_MAX - 50U);
    HOST_EXPECT(CanTelemetry_Init());

    host_tick_ms = 48U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);

    host_tick_ms = 49U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 1U);
}

static void TestFaultHistoryAndRetries(void)
{
    const CanFrame *event_frame;
    CanTelemetryDiagnostics snapshot;

    HostResetFakes(0U);
    host_fault_history[0].sequence = 10U;
    host_fault_history[0].fault = FAULT_DIAGNOSTIC_TEST;
    host_fault_history[0].event_type = FAULT_HISTORY_EVENT_ACTIVATED;
    host_fault_history[0].state_after_event = SYSTEM_STATE_FAULT;
    host_fault_history_count = 1U;
    HOST_EXPECT(CanTelemetry_Init());
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 0U);

    host_fault_history[1].sequence = 11U;
    host_fault_history[1].timestamp_ms = 0x12345678UL;
    host_fault_history[1].fault = FAULT_SAFETY_INPUT;
    host_fault_history[1].event_type = FAULT_HISTORY_EVENT_CLEARED;
    host_fault_history[1].state_after_event = SYSTEM_STATE_STANDBY;
    host_fault_history_count = 2U;
    CanTelemetry_Process();

    event_frame = HostFindLastFrame(CAN_PROTOCOL_FAULT_EVENT_ID);
    HOST_EXPECT(event_frame != NULL);
    HOST_EXPECT(event_frame->data[1] == 0U);
    HOST_EXPECT(event_frame->data[2] == CAN_PROTOCOL_EVENT_FAULT_CLEARED);
    HOST_EXPECT(event_frame->data[3] == CAN_PROTOCOL_FAULT_SAFETY_INPUT);
    HOST_EXPECT(event_frame->data[4] == CAN_PROTOCOL_STATE_STANDBY);
    HOST_EXPECT(event_frame->data[5] == 0x78U);
    HOST_EXPECT(event_frame->data[6] == 0x56U);
    HOST_EXPECT(event_frame->data[7] == 0x34U);

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());
    host_fault_history[0].sequence = 1U;
    host_fault_history[0].fault = FAULT_DIAGNOSTIC_TEST;
    host_fault_history[0].event_type = FAULT_HISTORY_EVENT_ACTIVATED;
    host_fault_history[0].state_after_event = SYSTEM_STATE_FAULT;
    host_fault_history_count = 1U;
    host_send_succeeds = false;

    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 1U);
    host_tick_ms = 9U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 1U);
    host_tick_ms = 10U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 2U);
    host_send_succeeds = true;
    host_tick_ms = 20U;
    CanTelemetry_Process();
    HOST_EXPECT(host_send_attempt_count == 3U);
    HOST_EXPECT(CanTelemetry_GetDiagnostics(&snapshot));
    HOST_EXPECT(snapshot.fault_events_sent == 1U);
    HOST_EXPECT(snapshot.fault_event_retries == 2U);
    HOST_EXPECT(snapshot.fault_events_dropped == 0U);
    HOST_EXPECT(snapshot.fault_event_queue_depth == 0U);
}

static void TestFaultEventOrderingAndOverflow(void)
{
    CanTelemetryDiagnostics snapshot;
    uint32_t index;

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());

    host_fault_history[0].sequence = 1U;
    host_fault_history[0].timestamp_ms = 10U;
    host_fault_history[0].fault = FAULT_DIAGNOSTIC_TEST;
    host_fault_history[0].event_type = FAULT_HISTORY_EVENT_ACTIVATED;
    host_fault_history[0].state_after_event = SYSTEM_STATE_FAULT;
    host_fault_history[1].sequence = 2U;
    host_fault_history[1].timestamp_ms = 20U;
    host_fault_history[1].fault = FAULT_DIAGNOSTIC_TEST;
    host_fault_history[1].event_type = FAULT_HISTORY_EVENT_CLEARED;
    host_fault_history[1].state_after_event = SYSTEM_STATE_STANDBY;
    host_fault_history_count = 2U;

    CanTelemetry_Process();
    CanTelemetry_Process();
    HOST_EXPECT(host_sent_frame_count == 2U);
    HOST_EXPECT(
        host_sent_frames[0].data[2] ==
        CAN_PROTOCOL_EVENT_FAULT_ACTIVATED
    );
    HOST_EXPECT(
        host_sent_frames[1].data[2] ==
        CAN_PROTOCOL_EVENT_FAULT_CLEARED
    );
    HOST_EXPECT(host_sent_frames[0].data[1] == 0U);
    HOST_EXPECT(host_sent_frames[1].data[1] == 1U);

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());

    for (index = 0U; index < 12U; index++)
    {
        host_fault_history[index].sequence = index + 1U;
        host_fault_history[index].fault = FAULT_DIAGNOSTIC_TEST;
        host_fault_history[index].event_type =
            FAULT_HISTORY_EVENT_ACTIVATED;
        host_fault_history[index].state_after_event = SYSTEM_STATE_FAULT;
    }
    host_fault_history_count = 12U;

    CanTelemetry_Process();
    HOST_EXPECT(CanTelemetry_GetDiagnostics(&snapshot));
    HOST_EXPECT(snapshot.fault_events_enqueued == 8U);
    HOST_EXPECT(snapshot.fault_events_dropped == 4U);
    HOST_EXPECT(snapshot.fault_event_queue_depth == 7U);
}

static void TestEventDropAndWatchdog(void)
{
    CanTelemetryDiagnostics snapshot;
    const CanFrame *frame;

    HostResetFakes(0U);
    host_reset_cause = RESET_CAUSE_INDEPENDENT_WATCHDOG;
    HOST_EXPECT(CanTelemetry_Init());
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_FAULT_EVENT_ID);
    HOST_EXPECT(frame != NULL);
    HOST_EXPECT(frame->data[2] == CAN_PROTOCOL_EVENT_WATCHDOG_RESET);
    HOST_EXPECT(frame->data[3] == CAN_PROTOCOL_FAULT_WATCHDOG_RESET);

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());
    host_fault_history[0].sequence = 1U;
    host_fault_history[0].fault = FAULT_DIAGNOSTIC_TEST;
    host_fault_history[0].event_type = FAULT_HISTORY_EVENT_ACTIVATED;
    host_fault_history_count = 1U;
    host_send_succeeds = false;
    CanTelemetry_Process();
    host_tick_ms = 10U;
    CanTelemetry_Process();
    host_tick_ms = 20U;
    CanTelemetry_Process();
    HOST_EXPECT(CanTelemetry_GetDiagnostics(&snapshot));
    HOST_EXPECT(snapshot.fault_events_dropped == 1U);
    HOST_EXPECT(snapshot.fault_event_queue_depth == 0U);
}

static void TestTimeoutAndBusOffEvents(void)
{
    const CanFrame *frame;

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());
    host_protocol_diagnostics.communication_timeouts = 1U;
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_FAULT_EVENT_ID);
    HOST_EXPECT(frame != NULL);
    HOST_EXPECT(
        frame->data[2] ==
        CAN_PROTOCOL_EVENT_COMMUNICATION_TIMEOUT
    );

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());
    host_service_diagnostics.bus_off_entries = 1U;
    CanTelemetry_Process();
    frame = HostFindLastFrame(CAN_PROTOCOL_FAULT_EVENT_ID);
    HOST_EXPECT(frame != NULL);
    HOST_EXPECT(frame->data[2] == CAN_PROTOCOL_EVENT_CAN_BUS_OFF);
    HOST_EXPECT(frame->data[3] == CAN_PROTOCOL_FAULT_CAN_BUS_OFF);
}

static void TestLoopbackObservation(void)
{
    CanFrame frame = {0};
    CanTelemetryDiagnostics snapshot;

    HostResetFakes(0U);
    HOST_EXPECT(CanTelemetry_Init());

    frame.id_type = CAN_ID_STANDARD;
    frame.data_length = CAN_PROTOCOL_FRAME_LENGTH;
    frame.data[0] = CAN_PROTOCOL_VERSION;

    frame.id = CAN_PROTOCOL_STATUS_ID;
    HOST_EXPECT(CanTelemetry_HandleFrame(&frame));
    frame.id = CAN_PROTOCOL_ANALOG_ID;
    HOST_EXPECT(CanTelemetry_HandleFrame(&frame));
    frame.id = CAN_PROTOCOL_FAULT_EVENT_ID;
    HOST_EXPECT(CanTelemetry_HandleFrame(&frame));
    frame.id = CAN_PROTOCOL_DIAGNOSTIC_ID;
    HOST_EXPECT(CanTelemetry_HandleFrame(&frame));

    frame.data_length = 7U;
    HOST_EXPECT(CanTelemetry_HandleFrame(&frame));

    frame.data_length = CAN_PROTOCOL_FRAME_LENGTH;
    frame.data[0] = 0x20U;
    HOST_EXPECT(CanTelemetry_HandleFrame(&frame));

    frame.id = 0x555U;
    HOST_EXPECT(!CanTelemetry_HandleFrame(&frame));

    HOST_EXPECT(CanTelemetry_GetDiagnostics(&snapshot));
    HOST_EXPECT(snapshot.status_frames_received == 1U);
    HOST_EXPECT(snapshot.analog_frames_received == 1U);
    HOST_EXPECT(snapshot.fault_events_received == 1U);
    HOST_EXPECT(snapshot.diagnostic_frames_received == 1U);
    HOST_EXPECT(snapshot.malformed_frames_received == 2U);
}

static void TestRuntimeNodeAndConfiguredPeriods(void)
{
    const CanTelemetryConfiguration configuration =
    {
        .status_period_ms = CAN_TELEMETRY_STATUS_PERIOD_MIN_MS,
        .analog_period_ms = CAN_TELEMETRY_ANALOG_PERIOD_MIN_MS,
        .diagnostic_period_ms = CAN_TELEMETRY_DIAGNOSTIC_PERIOD_MIN_MS
    };
    CanTelemetryDiagnostics snapshot;
    CanFrame observed = {0};

    HostResetFakes(0U);
    HOST_EXPECT(CanAddressing_Init(31U));
    HOST_EXPECT(CanTelemetry_InitWithConfiguration(&configuration));
    HOST_EXPECT(CanTelemetry_GetDiagnostics(&snapshot));
    HOST_EXPECT(snapshot.status_period_ms == 50U);
    HOST_EXPECT(snapshot.analog_period_ms == 100U);
    HOST_EXPECT(snapshot.diagnostic_period_ms == 500U);

    host_tick_ms = 49U;
    CanTelemetry_Process();
    HOST_EXPECT(host_sent_frame_count == 0U);
    host_tick_ms = 50U;
    CanTelemetry_Process();
    HOST_EXPECT(host_sent_frame_count == 1U);
    HOST_EXPECT(host_sent_frames[0].id == 0x25FU);

    host_tick_ms = 100U;
    CanTelemetry_Process();
    CanTelemetry_Process();
    HOST_EXPECT(HostFindLastFrame(0x27FU) != NULL);

    host_tick_ms = 500U;
    CanTelemetry_Process();
    CanTelemetry_Process();
    CanTelemetry_Process();
    HOST_EXPECT(HostFindLastFrame(0x2BFU) != NULL);

    observed.id = 0x29FU;
    observed.id_type = CAN_ID_STANDARD;
    observed.data_length = CAN_PROTOCOL_FRAME_LENGTH;
    observed.data[0] = CAN_PROTOCOL_VERSION;
    HOST_EXPECT(CanTelemetry_HandleFrame(&observed));
    observed.id = CAN_PROTOCOL_FAULT_EVENT_ID;
    HOST_EXPECT(!CanTelemetry_HandleFrame(&observed));
}

static void RunTest(
    const char *name,
    void (*test_function)(void)
)
{
    const uint32_t failures_before = host_failure_count;

    test_function();

    (void)printf(
        "%s: %s\n",
        name,
        host_failure_count == failures_before ? "PASS" : "FAIL"
    );
}

int main(void)
{
    RunTest("dependency_failure", TestDependencyFailure);
    RunTest("initialization_status", TestInitializationAndStatusSchedule);
    RunTest("lease_encoding", TestLeaseEncoding);
    RunTest("analog_range_states", TestAnalogRangeStates);
    RunTest("analog_diagnostic", TestAnalogAndDiagnosticPayloads);
    RunTest("rolling_counter_wrap", TestRollingCounterWrap);
    RunTest("priorities_pause", TestPrioritiesAndPause);
    RunTest("tick_wraparound", TestTickWraparound);
    RunTest("fault_retry", TestFaultHistoryAndRetries);
    RunTest("fault_order_overflow", TestFaultEventOrderingAndOverflow);
    RunTest("event_drop_watchdog", TestEventDropAndWatchdog);
    RunTest("timeout_busoff_event", TestTimeoutAndBusOffEvents);
    RunTest("loopback_observation", TestLoopbackObservation);
    RunTest(
        "runtime_node_periods",
        TestRuntimeNodeAndConfiguredPeriods
    );

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
