/**
 * @file can_protocol_host_test.c
 * @brief Host integration coverage for telemetry queries and CAN bus-off safety.
 */

#include "can_protocol.h"

#include "analog_monitor.h"
#include "can_addressing.h"
#include "can_control_lease.h"
#include "can_service.h"
#include "fault_manager.h"
#include "pwm_control.h"
#include "reset_diagnostics.h"
#include "safety_input.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_RESPONSE_CAPACITY  128U

static uint32_t host_tick_ms;
static bool host_service_ready;
static CanServiceDiagnostics host_service_diagnostics;
static CanFrame host_responses[HOST_RESPONSE_CAPACITY];
static uint32_t host_response_count;

static CanControlLeaseSnapshot host_lease_snapshot;
static bool host_expiration_event_pending;
static uint32_t host_forced_invalidation_calls;

static SystemState host_system_state;
static FaultId host_fault;
static bool host_safety_active;
static bool host_output_enabled;
static bool host_pwm_ready;
static uint8_t host_pwm_requested;
static uint8_t host_pwm_applied;
static uint32_t host_safe_off_calls;
static uint32_t host_stop_event_calls;
static bool host_maintenance_run_inhibited;

static AnalogMonitorSnapshot host_analog_snapshot;
static ResetCause host_reset_cause;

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
    if (!host_service_ready ||
        (frame == NULL) ||
        (host_response_count >= HOST_RESPONSE_CAPACITY))
    {
        return false;
    }

    host_responses[host_response_count] = *frame;
    host_response_count++;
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

void CanControlLease_Init(void)
{
    memset(&host_lease_snapshot, 0, sizeof(host_lease_snapshot));
    host_lease_snapshot.initialized = true;
    host_expiration_event_pending = false;
}

CanControlLeaseResult CanControlLease_Acquire(
    uint8_t client_id,
    uint16_t requested_duration_ms,
    uint8_t *session_token,
    uint16_t *effective_duration_ms
)
{
    if ((client_id == 0U) ||
        (session_token == NULL) ||
        (effective_duration_ms == NULL))
    {
        return CAN_CONTROL_LEASE_RESULT_INVALID_CLIENT;
    }

    host_lease_snapshot.active = true;
    host_lease_snapshot.client_id = client_id;
    host_lease_snapshot.session_token = 1U;
    host_lease_snapshot.lease_duration_ms =
        requested_duration_ms == 0U ?
            CAN_CONTROL_LEASE_DEFAULT_DURATION_MS :
            requested_duration_ms;
    host_lease_snapshot.remaining_duration_ms =
        host_lease_snapshot.lease_duration_ms;
    *session_token = 1U;
    *effective_duration_ms =
        host_lease_snapshot.lease_duration_ms;
    return CAN_CONTROL_LEASE_RESULT_OK;
}

CanControlLeaseResult CanControlLease_Renew(
    uint8_t client_id,
    uint8_t session_token
)
{
    if (!host_lease_snapshot.active ||
        (client_id != host_lease_snapshot.client_id))
    {
        return CAN_CONTROL_LEASE_RESULT_NOT_ACTIVE;
    }

    if (session_token != host_lease_snapshot.session_token)
    {
        return CAN_CONTROL_LEASE_RESULT_INVALID_TOKEN;
    }

    return CAN_CONTROL_LEASE_RESULT_OK;
}

CanControlLeaseResult CanControlLease_Release(
    uint8_t client_id,
    uint8_t session_token
)
{
    if (!host_lease_snapshot.active ||
        (client_id != host_lease_snapshot.client_id) ||
        (session_token != host_lease_snapshot.session_token))
    {
        return CAN_CONTROL_LEASE_RESULT_NOT_ACTIVE;
    }

    host_lease_snapshot.active = false;
    host_lease_snapshot.client_id = 0U;
    host_lease_snapshot.session_token = 0U;
    return CAN_CONTROL_LEASE_RESULT_OK;
}

bool CanControlLease_ForceInvalidate(void)
{
    if (!host_lease_snapshot.active)
    {
        return false;
    }

    host_forced_invalidation_calls++;
    host_lease_snapshot.active = false;
    host_lease_snapshot.client_id = 0U;
    host_lease_snapshot.session_token = 0U;
    return true;
}

void CanControlLease_Process(void)
{
}

bool CanControlLease_ConsumeExpirationEvent(void)
{
    const bool was_pending =
        host_expiration_event_pending;
    host_expiration_event_pending = false;
    return was_pending;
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

bool FaultManager_IsActive(void)
{
    return host_fault != FAULT_NONE;
}

FaultId FaultManager_GetActiveFault(void)
{
    return host_fault;
}

bool FaultManager_Clear(void)
{
    host_fault = FAULT_NONE;
    return true;
}

bool SafetyInput_IsActive(void)
{
    return host_safety_active;
}

bool MaintenanceAuthorization_IsRunInhibited(void)
{
    return host_maintenance_run_inhibited;
}

SystemState SystemStateMachine_GetState(void)
{
    return host_system_state;
}

bool SystemStateMachine_HandleEvent(
    SystemEvent event
)
{
    if ((event == SYSTEM_EVENT_STOP_REQUEST) &&
        (host_system_state == SYSTEM_STATE_RUNNING))
    {
        host_stop_event_calls++;
        host_system_state = SYSTEM_STATE_STANDBY;
        return true;
    }

    if ((event == SYSTEM_EVENT_RUN_REQUEST) &&
        (host_system_state == SYSTEM_STATE_STANDBY))
    {
        host_system_state = SYSTEM_STATE_RUNNING;
        return true;
    }

    return false;
}

bool OutputControl_IsEnabled(void)
{
    return host_output_enabled;
}

bool PwmControl_IsReady(void)
{
    return host_pwm_ready;
}

bool PwmControl_SetDutyPercent(
    uint8_t duty_percent
)
{
    if (duty_percent > 100U)
    {
        return false;
    }

    host_pwm_requested = duty_percent;
    return true;
}

uint8_t PwmControl_GetRequestedDutyPercent(void)
{
    return host_pwm_requested;
}

uint8_t PwmControl_GetAppliedDutyPercent(void)
{
    return host_pwm_applied;
}

void PwmControl_ForceSafeOff(void)
{
    host_safe_off_calls++;
    host_pwm_requested = 0U;
    host_pwm_applied = 0U;
}

bool PwmControl_GetDiagnosticSnapshot(
    PwmControlDiagnosticSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->ready = host_pwm_ready;
    snapshot->channel_count = PWM_CONTROL_CHANNEL_COUNT;
    snapshot->requested_percent[0] = host_pwm_requested;
    snapshot->applied_percent[0] = host_pwm_applied;
    return true;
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
    memset(
        &host_service_diagnostics,
        0,
        sizeof(host_service_diagnostics)
    );
    host_service_diagnostics.ready = true;
    host_service_diagnostics.successful_transmissions = 100U;
    host_service_diagnostics.successful_receptions = 200U;
    host_service_diagnostics.transmit_mailbox_unavailable = 3U;
    host_service_diagnostics.transmit_failures = 4U;
    host_service_diagnostics.receive_failures = 5U;
    host_service_diagnostics.receive_error_counter = 6U;
    host_service_diagnostics.transmit_error_counter = 7U;

    memset(host_responses, 0, sizeof(host_responses));
    host_response_count = 0U;

    memset(&host_lease_snapshot, 0, sizeof(host_lease_snapshot));
    host_lease_snapshot.initialized = true;
    host_expiration_event_pending = false;
    host_forced_invalidation_calls = 0U;

    host_system_state = SYSTEM_STATE_STANDBY;
    host_fault = FAULT_NONE;
    host_safety_active = false;
    host_output_enabled = false;
    host_pwm_ready = true;
    host_pwm_requested = 0U;
    host_pwm_applied = 0U;
    host_safe_off_calls = 0U;
    host_stop_event_calls = 0U;
    host_maintenance_run_inhibited = false;

    memset(&host_analog_snapshot, 0, sizeof(host_analog_snapshot));
    host_analog_snapshot.voltage_mv = 2500U;
    host_analog_snapshot.range_status = ANALOG_RANGE_NORMAL;
    host_analog_snapshot.measurement_valid = true;
    host_reset_cause = RESET_CAUSE_PIN;
}

static CanFrame HostCreateRequest(
    uint8_t sequence,
    uint8_t opcode
)
{
    CanFrame request = {0};

    request.id = CAN_PROTOCOL_REQUEST_ID;
    request.id_type = CAN_ID_STANDARD;
    request.data_length = CAN_PROTOCOL_FRAME_LENGTH;
    request.data[0] = CAN_PROTOCOL_VERSION;
    request.data[1] = sequence;
    request.data[2] = opcode;
    request.data[3] = 0x42U;
    return request;
}

static const CanFrame *HostSubmitRequest(
    const CanFrame *request
)
{
    const uint32_t previous_response_count =
        host_response_count;

    HOST_EXPECT(CanProtocol_HandleFrame(request));
    HOST_EXPECT(CanProtocol_HasPendingResponses());
    CanProtocol_Process();
    HOST_EXPECT(!CanProtocol_HasPendingResponses());
    HOST_EXPECT(host_response_count == previous_response_count + 1U);

    return &host_responses[host_response_count - 1U];
}

static void TestRateLimitAndDuplicate(void)
{
    CanFrame request;
    const CanFrame *response;
    CanProtocolDiagnostics diagnostics;

    HostResetFakes(0U);
    HOST_EXPECT(CanProtocol_Init());

    request = HostCreateRequest(
        1U,
        CAN_PROTOCOL_COMMAND_GET_STATUS
    );
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);

    host_tick_ms = 1U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);
    HOST_EXPECT(CanProtocol_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.duplicate_requests == 1U);

    request.data[1] = 2U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_RATE_LIMITED);

    host_tick_ms = 20U;
    request.data[1] = 3U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);
}

static void TestRateLimitTickWrap(void)
{
    CanFrame request;
    const CanFrame *response;

    HostResetFakes(UINT32_MAX - 9U);
    HOST_EXPECT(CanProtocol_Init());
    request = HostCreateRequest(
        1U,
        CAN_PROTOCOL_COMMAND_GET_STATUS
    );
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);

    host_tick_ms = 9U;
    request.data[1] = 2U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_RATE_LIMITED);

    host_tick_ms = 10U;
    request.data[1] = 3U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);
}

static void TestGetAnalog(void)
{
    CanFrame request;
    const CanFrame *response;

    HostResetFakes(0U);
    host_analog_snapshot.voltage_mv = 70000U;
    host_analog_snapshot.range_status = ANALOG_RANGE_OVERVOLTAGE;
    HOST_EXPECT(CanProtocol_Init());

    request = HostCreateRequest(
        1U,
        CAN_PROTOCOL_COMMAND_GET_ANALOG
    );
    response = HostSubmitRequest(&request);

    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);
    HOST_EXPECT(response->data[5] == 0xFFU);
    HOST_EXPECT(response->data[6] == 0xFFU);
    HOST_EXPECT(
        response->data[7] ==
        (CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID |
         CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED |
         CAN_PROTOCOL_ANALOG_OVER_RANGE)
    );
}

static void TestDiagnosticPages(void)
{
    CanFrame request;
    const CanFrame *response;
    uint8_t page;

    HostResetFakes(0U);
    HOST_EXPECT(CanProtocol_Init());

    for (page = 0U;
         page < (uint8_t)CAN_PROTOCOL_DIAGNOSTIC_PAGE_COUNT;
         page++)
    {
        host_tick_ms = (uint32_t)page *
            CAN_PROTOCOL_GET_DIAGNOSTICS_INTERVAL_MS;
        request = HostCreateRequest(
            (uint8_t)(page + 1U),
            CAN_PROTOCOL_COMMAND_GET_DIAGNOSTICS
        );
        request.data[4] = page;
        response = HostSubmitRequest(&request);

        HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);
        HOST_EXPECT(response->data[5] == page);

        if (page ==
            CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_TX_SUCCESS)
        {
            HOST_EXPECT(response->data[6] == 100U);
            HOST_EXPECT(response->data[7] == 0U);
        }
        else if (page ==
                 CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_RX_SUCCESS)
        {
            HOST_EXPECT(response->data[6] == 200U);
            HOST_EXPECT(response->data[7] == 0U);
        }
        else if (page ==
                 CAN_PROTOCOL_DIAGNOSTIC_PAGE_CAN_ERROR_COUNTERS)
        {
            HOST_EXPECT(response->data[6] == 6U);
            HOST_EXPECT(response->data[7] == 7U);
        }
    }

    host_tick_ms += CAN_PROTOCOL_GET_DIAGNOSTICS_INTERVAL_MS;
    request = HostCreateRequest(
        0x40U,
        CAN_PROTOCOL_COMMAND_GET_DIAGNOSTICS
    );
    request.data[4] =
        CAN_PROTOCOL_DIAGNOSTIC_PAGE_COUNT;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(
        response->data[3] ==
        CAN_PROTOCOL_RESULT_INVALID_PARAMETER
    );
}

static void TestEncodingHelpers(void)
{
    AnalogMonitorSnapshot snapshot = {0};

    HOST_EXPECT(
        CanProtocol_EncodeSystemState(SYSTEM_STATE_RUNNING) ==
        CAN_PROTOCOL_STATE_RUNNING
    );
    HOST_EXPECT(
        CanProtocol_EncodeFault(FAULT_SAFETY_INPUT) ==
        CAN_PROTOCOL_FAULT_SAFETY_INPUT
    );
    HOST_EXPECT(
        CanProtocol_EncodeFault(FAULT_OUTPUT_CONTROL) ==
        CAN_PROTOCOL_FAULT_INTERNAL_MONITOR
    );
    HOST_EXPECT(
        CanProtocol_EncodeFault(
            FAULT_ANALOG_MEASUREMENT_INVALID) ==
        CAN_PROTOCOL_FAULT_INTERNAL_MONITOR
    );
    HOST_EXPECT(
        CanProtocol_EncodeAnalogRange(&snapshot) ==
        CAN_PROTOCOL_ANALOG_RANGE_NOT_VALID
    );

    snapshot.measurement_valid = true;
    snapshot.range_status = ANALOG_RANGE_STALE;
    HOST_EXPECT(
        CanProtocol_EncodeAnalogRange(&snapshot) ==
        CAN_PROTOCOL_ANALOG_RANGE_NOT_VALID
    );
    HOST_EXPECT(CanProtocol_EncodeAnalogQuality(&snapshot) == 0U);

    snapshot.measurement_valid = true;
    snapshot.range_status = ANALOG_RANGE_UNDERVOLTAGE;
    HOST_EXPECT(
        CanProtocol_EncodeAnalogRange(&snapshot) ==
        CAN_PROTOCOL_ANALOG_RANGE_UNDER
    );
    HOST_EXPECT(
        CanProtocol_EncodeAnalogQuality(&snapshot) ==
        (CAN_PROTOCOL_ANALOG_MEASUREMENT_VALID |
         CAN_PROTOCOL_ANALOG_FILTER_INITIALIZED |
         CAN_PROTOCOL_ANALOG_UNDER_RANGE)
    );
}

static void TestBusOffSafePath(void)
{
    HostResetFakes(0U);
    HOST_EXPECT(CanProtocol_Init());

    host_lease_snapshot.active = true;
    host_lease_snapshot.client_id = 0x42U;
    host_lease_snapshot.session_token = 0x11U;
    host_system_state = SYSTEM_STATE_RUNNING;
    host_pwm_requested = 75U;
    host_pwm_applied = 75U;
    host_service_diagnostics.bus_off_entries = 1U;
    host_service_diagnostics.bus_off_active = true;

    CanProtocol_Process();

    HOST_EXPECT(host_forced_invalidation_calls == 1U);
    HOST_EXPECT(!host_lease_snapshot.active);
    HOST_EXPECT(host_safe_off_calls == 1U);
    HOST_EXPECT(host_pwm_requested == 0U);
    HOST_EXPECT(host_pwm_applied == 0U);
    HOST_EXPECT(host_stop_event_calls == 1U);
    HOST_EXPECT(host_system_state == SYSTEM_STATE_STANDBY);

    /*
     * A stale RUNNING/output state must still be made safe when ownership is
     * already absent. Shutdown cannot depend on the lease snapshot.
     */
    host_system_state = SYSTEM_STATE_RUNNING;
    host_pwm_requested = 50U;
    host_pwm_applied = 50U;
    host_service_diagnostics.bus_off_entries = 2U;

    CanProtocol_Process();

    HOST_EXPECT(host_forced_invalidation_calls == 1U);
    HOST_EXPECT(host_safe_off_calls == 2U);
    HOST_EXPECT(host_pwm_requested == 0U);
    HOST_EXPECT(host_pwm_applied == 0U);
    HOST_EXPECT(host_stop_event_calls == 2U);
    HOST_EXPECT(host_system_state == SYSTEM_STATE_STANDBY);
}

static void TestMaintenanceRunInhibit(void)
{
    CanFrame request;
    const CanFrame *response;

    HostResetFakes(0U);
    HOST_EXPECT(CanProtocol_Init());

    request = HostCreateRequest(
        1U,
        CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL
    );
    request.data[5] = 0xE8U;
    request.data[6] = 0x03U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);
    HOST_EXPECT(response->data[5] == 1U);

    host_maintenance_run_inhibited = true;
    request = HostCreateRequest(2U, CAN_PROTOCOL_COMMAND_RUN);
    request.data[4] = 1U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_INVALID_STATE);
    HOST_EXPECT(host_system_state == SYSTEM_STATE_STANDBY);

    host_maintenance_run_inhibited = false;
    request.data[1] = 3U;
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);
    HOST_EXPECT(host_system_state == SYSTEM_STATE_RUNNING);
}

static void TestRuntimeNodeRouting(void)
{
    CanFrame request;
    CanFrame default_node_request;
    const CanFrame *response;

    HostResetFakes(0U);
    HOST_EXPECT(CanAddressing_Init(2U));
    HOST_EXPECT(CanProtocol_Init());

    request = HostCreateRequest(90U, CAN_PROTOCOL_COMMAND_PING);
    request.id = CanAddressing_GetRequestId();
    response = HostSubmitRequest(&request);
    HOST_EXPECT(response->id == 0x222U);
    HOST_EXPECT(response->data[3] == CAN_PROTOCOL_RESULT_OK);

    default_node_request = HostCreateRequest(
        91U,
        CAN_PROTOCOL_COMMAND_PING
    );
    HOST_EXPECT(!CanProtocol_HandleFrame(&default_node_request));
    HOST_EXPECT(!CanProtocol_HasPendingResponses());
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
    RunTest("rate_duplicate", TestRateLimitAndDuplicate);
    RunTest("rate_tick_wrap", TestRateLimitTickWrap);
    RunTest("get_analog", TestGetAnalog);
    RunTest("diagnostic_pages", TestDiagnosticPages);
    RunTest("encoding_helpers", TestEncodingHelpers);
    RunTest("bus_off_safe_path", TestBusOffSafePath);
    RunTest("maintenance_run_inhibit", TestMaintenanceRunInhibit);
    RunTest("runtime_node_routing", TestRuntimeNodeRouting);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
