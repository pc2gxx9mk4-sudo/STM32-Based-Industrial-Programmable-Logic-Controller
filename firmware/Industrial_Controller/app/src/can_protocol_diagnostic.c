/**
 * @file can_protocol_diagnostic.c
 * @brief Implements the safe non-blocking CAN protocol diagnostic suite.
 */

#include "can_protocol_diagnostic.h"

#include "can_addressing.h"
#include "can_control_lease.h"
#include "can_protocol.h"
#include "can_protocol_definition.h"
#include "firmware_version.h"
#include "pwm_control.h"
#include "system_state_machine.h"

#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * @brief Maximum time allowed for a request to enter a CAN TX mailbox.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_SEND_TIMEOUT_MS       50U

/**
 * @brief Maximum time allowed for one command response.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_RESPONSE_TIMEOUT_MS   100U

/**
 * @brief Additional delay after the requested lease expiration time.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_EXPIRY_GUARD_MS       50U

/**
 * @brief Maximum additional time allowed for local lease expiration.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_EXPIRY_FAILURE_MS     500U

/**
 * @brief Primary client identifier used by the diagnostic suite.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID             0x5AU

/**
 * @brief Competing client used to verify exclusive ownership.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_COMPETING_CLIENT_ID   0xA5U

/**
 * @brief Initial request sequence number.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE      0xA0U

/**
 * @brief Long lease used during normal ownership tests.
 *
 * The maximum supported lease avoids unintended expiration while the
 * diagnostic executes its intermediate request and response tests.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_NORMAL_LEASE_MS       \
    CAN_CONTROL_LEASE_MAX_DURATION_MS

/**
 * @brief Short lease used specifically for timeout validation.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_TIMEOUT_LEASE_MS      \
    CAN_CONTROL_LEASE_MIN_DURATION_MS

/**
 * @brief Number of tests in the complete safe diagnostic suite.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT            25U

/**
 * @brief Internal execution phases.
 */
typedef enum
{
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE = 0,
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_SEND_REQUEST,
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_RESPONSE,
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_LEASE_EXPIRY
} CanProtocolDiagnosticPhase;

/**
 * @brief Ordered list of tests executed by the diagnostic suite.
 */
static const CanProtocolDiagnosticTest test_order[] =
{
    CAN_PROTOCOL_DIAGNOSTIC_TEST_PING,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS_RATE_LIMITED,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_VERSION,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LENGTH,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_CLIENT_ID,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_UNSUPPORTED_COMMAND,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_RESERVED_FIELD,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_ANALOG,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS_RATE_LIMITED,

    CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_CONTROL,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_DUPLICATE_ACQUIRE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_SEQUENCE_CONFLICT,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_SECOND_CLIENT_BUSY,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_TOKEN_KEEPALIVE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_KEEPALIVE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_CONTROL,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_KEEPALIVE_AFTER_RELEASE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_DEFAULT_LEASE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_DEFAULT_LEASE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_SHORT_LEASE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LONG_LEASE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_TIMEOUT_LEASE,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_VERIFY_TIMEOUT_RELEASED
};

_Static_assert(
    (sizeof(test_order) /
     sizeof(test_order[0])) ==
        CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT,
    "CAN protocol diagnostic test-count mismatch"
);

/**
 * @brief Current public diagnostic state and counters.
 */
static CanProtocolDiagnosticSnapshot diagnostic_snapshot;

/**
 * @brief Current internal execution phase.
 */
static CanProtocolDiagnosticPhase diagnostic_phase =
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE;

/**
 * @brief Zero-based index into test_order.
 */
static uint8_t current_test_index = 0U;

/**
 * @brief Sequence number assigned to the next new request.
 */
static uint8_t next_sequence =
    CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE;

/**
 * @brief Request currently being transmitted or awaiting a response.
 */
static CanFrame active_request;

/**
 * @brief Original successful ACQUIRE_CONTROL request.
 *
 * The exact frame is reused to verify duplicate-response behavior.
 */
static CanFrame original_acquire_request;

/**
 * @brief Session token from the lease preceding the timeout test.
 */
static uint8_t previous_session_token = 0U;

/**
 * @brief Tick captured when the complete suite started.
 */
static uint32_t suite_start_tick_ms = 0U;

/**
 * @brief Tick captured when the current phase started.
 */
static uint32_t phase_start_tick_ms = 0U;

/**
 * @brief Increments one counter without unsigned wraparound.
 *
 * @param counter Counter to increment.
 */
static void CanProtocolDiagnostic_IncrementCounter(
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
 * @brief Reads one little-endian 16-bit value.
 */
static uint16_t CanProtocolDiagnostic_ReadUint16(
    uint8_t low_byte,
    uint8_t high_byte
)
{
    return
        (uint16_t)low_byte |
        ((uint16_t)high_byte << 8U);
}

/**
 * @brief Writes one little-endian 16-bit value.
 */
static void CanProtocolDiagnostic_WriteUint16(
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
 * @brief Returns a new request sequence number.
 */
static uint8_t CanProtocolDiagnostic_GetNextSequence(void)
{
    const uint8_t sequence =
        next_sequence;

    next_sequence++;

    return sequence;
}

/**
 * @brief Returns a nonzero token guaranteed to differ from the valid token.
 */
static uint8_t CanProtocolDiagnostic_GetInvalidToken(void)
{
    uint8_t invalid_token =
        (uint8_t)(
            diagnostic_snapshot
                .captured_session_token +
            1U
        );

    if (invalid_token == 0U)
    {
        invalid_token = 1U;
    }

    if (invalid_token ==
        diagnostic_snapshot.captured_session_token)
    {
        invalid_token ^= 0x80U;

        if (invalid_token == 0U)
        {
            invalid_token = 1U;
        }
    }

    return invalid_token;
}

/**
 * @brief Checks whether the controller is in the safe diagnostic state.
 */
static bool CanProtocolDiagnostic_IsSafeControllerState(void)
{
    PwmControlDiagnosticSnapshot snapshot;
    PwmControlChannel channel;

    if (SystemStateMachine_GetState() !=
        SYSTEM_STATE_STANDBY)
    {
        return false;
    }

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
 * @brief Checks whether the suite may safely begin.
 */
static bool CanProtocolDiagnostic_CheckPreconditions(void)
{
    CanControlLeaseSnapshot lease_snapshot;

    if (!CanProtocolDiagnostic_IsSafeControllerState())
    {
        return false;
    }

    if (!CanControlLease_GetSnapshot(
            &lease_snapshot))
    {
        return false;
    }

    if (!lease_snapshot.initialized ||
        lease_snapshot.active ||
        lease_snapshot.expiration_event_pending)
    {
        return false;
    }

    return true;
}

/**
 * @brief Releases a diagnostic-owned lease after a failed suite.
 *
 * This cleanup path prevents a failed diagnostic from leaving remote
 * ownership active. It does not release ownership belonging to another
 * client.
 */
static void CanProtocolDiagnostic_CleanupLease(void)
{
    CanControlLeaseSnapshot lease_snapshot;

    if (!CanControlLease_GetSnapshot(
            &lease_snapshot))
    {
        return;
    }

    if (!lease_snapshot.active)
    {
        return;
    }

    if ((lease_snapshot.client_id !=
         CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID) &&
        (lease_snapshot.client_id !=
         CAN_PROTOCOL_DIAGNOSTIC_COMPETING_CLIENT_ID))
    {
        return;
    }

    (void)CanControlLease_Release(
        lease_snapshot.client_id,
        lease_snapshot.session_token
    );
}

/**
 * @brief Returns the currently selected test.
 */
static CanProtocolDiagnosticTest
CanProtocolDiagnostic_GetCurrentTest(void)
{
    if (current_test_index >=
        CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT)
    {
        return
            CAN_PROTOCOL_DIAGNOSTIC_TEST_COMPLETE;
    }

    return
        test_order[current_test_index];
}

/**
 * @brief Prepares a normal eight-byte request.
 */
static void CanProtocolDiagnostic_PrepareBaseRequest(
    uint8_t opcode,
    uint8_t client_id,
    uint8_t session_token,
    CanProtocolResult expected_result
)
{
    memset(
        &active_request,
        0,
        sizeof(active_request)
    );

    active_request.id =
        CanAddressing_GetRequestId();

    active_request.id_type =
        CAN_ID_STANDARD;

    active_request.data_length =
        CAN_PROTOCOL_FRAME_LENGTH;

    active_request.data[0] =
        CAN_PROTOCOL_VERSION;

    active_request.data[1] =
        CanProtocolDiagnostic_GetNextSequence();

    active_request.data[2] =
        opcode;

    active_request.data[3] =
        client_id;

    active_request.data[4] =
        session_token;

    diagnostic_snapshot.expected_result_code =
        (uint8_t)expected_result;

    diagnostic_snapshot.actual_result_code =
        0xFFU;
}

/**
 * @brief Prepares the VERIFY_TIMEOUT_RELEASED KEEPALIVE request.
 */
static void
CanProtocolDiagnostic_PrepareTimeoutVerificationRequest(void)
{
    CanProtocolDiagnostic_PrepareBaseRequest(
        CAN_PROTOCOL_COMMAND_KEEPALIVE,
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
        diagnostic_snapshot.captured_session_token,
        CAN_PROTOCOL_RESULT_CONTROL_NOT_OWNED
    );

    diagnostic_phase =
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_SEND_REQUEST;

    phase_start_tick_ms =
        HAL_GetTick();
}

/**
 * @brief Prepares the request for the current test.
 */
static bool CanProtocolDiagnostic_PrepareCurrentRequest(void)
{
    const CanProtocolDiagnosticTest current_test =
        CanProtocolDiagnostic_GetCurrentTest();

    diagnostic_snapshot.current_test =
        current_test;

    diagnostic_snapshot.expected_result_code =
        0U;

    diagnostic_snapshot.actual_result_code =
        0xFFU;

    switch (current_test)
    {
        case CAN_PROTOCOL_DIAGNOSTIC_TEST_PING:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_PING,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_OK
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_GET_STATUS,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_OK
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS_RATE_LIMITED:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_GET_STATUS,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_RATE_LIMITED
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_ANALOG:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_GET_ANALOG,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_OK
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_GET_DIAGNOSTICS,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                CAN_PROTOCOL_DIAGNOSTIC_PAGE_RECEIVED_REQUESTS,
                CAN_PROTOCOL_RESULT_OK
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS_RATE_LIMITED:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_GET_DIAGNOSTICS,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                CAN_PROTOCOL_DIAGNOSTIC_PAGE_ACCEPTED_REQUESTS,
                CAN_PROTOCOL_RESULT_RATE_LIMITED
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_VERSION:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_PING,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_INVALID_VERSION
            );

            active_request.data[0] =
                0x20U;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LENGTH:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_PING,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_INVALID_LENGTH
            );

            active_request.data_length =
                CAN_PROTOCOL_FRAME_LENGTH - 1U;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_CLIENT_ID:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_PING,
                0U,
                0U,
                CAN_PROTOCOL_RESULT_INVALID_PARAMETER
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_UNSUPPORTED_COMMAND:
            CanProtocolDiagnostic_PrepareBaseRequest(
                0x7FU,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_UNSUPPORTED_COMMAND
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RESERVED_FIELD:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_GET_STATUS,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO
            );

            active_request.data[4] =
                1U;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_CONTROL:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_OK
            );

            diagnostic_snapshot
                .requested_lease_duration_ms =
                CAN_PROTOCOL_DIAGNOSTIC_NORMAL_LEASE_MS;

            CanProtocolDiagnostic_WriteUint16(
                diagnostic_snapshot
                    .requested_lease_duration_ms,
                &active_request.data[5],
                &active_request.data[6]
            );

            active_request.data[7] =
                0U;

            original_acquire_request =
                active_request;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_DUPLICATE_ACQUIRE:
            active_request =
                original_acquire_request;

            diagnostic_snapshot.expected_result_code =
                CAN_PROTOCOL_RESULT_OK;

            diagnostic_snapshot.actual_result_code =
                0xFFU;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_SEQUENCE_CONFLICT:
            active_request =
                original_acquire_request;

            /*
             * Reuse the same client and sequence but change the requested
             * lease duration. This must be rejected as a sequence conflict.
             */
            active_request.data[5] ^= 0x01U;

            diagnostic_snapshot.expected_result_code =
                CAN_PROTOCOL_RESULT_DUPLICATE_CONFLICT;

            diagnostic_snapshot.actual_result_code =
                0xFFU;
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_SECOND_CLIENT_BUSY:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_COMPETING_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_CONTROL_BUSY
            );

            CanProtocolDiagnostic_WriteUint16(
                CAN_PROTOCOL_DIAGNOSTIC_NORMAL_LEASE_MS,
                &active_request.data[5],
                &active_request.data[6]
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_TOKEN_KEEPALIVE:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_KEEPALIVE,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                CanProtocolDiagnostic_GetInvalidToken(),
                CAN_PROTOCOL_RESULT_INVALID_SESSION
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_KEEPALIVE:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_KEEPALIVE,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                diagnostic_snapshot.captured_session_token,
                CAN_PROTOCOL_RESULT_OK
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_CONTROL:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_RELEASE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                diagnostic_snapshot.captured_session_token,
                CAN_PROTOCOL_RESULT_OK
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_KEEPALIVE_AFTER_RELEASE:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_KEEPALIVE,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                diagnostic_snapshot.captured_session_token,
                CAN_PROTOCOL_RESULT_CONTROL_NOT_OWNED
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_DEFAULT_LEASE:
            previous_session_token =
                diagnostic_snapshot.captured_session_token;

            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_OK
            );

            diagnostic_snapshot
                .requested_lease_duration_ms =
                CAN_CONTROL_LEASE_DEFAULT_DURATION_MS;

            /*
             * Request bytes 5 and 6 remain zero so the protocol must resolve
             * the documented default duration.
             */
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_DEFAULT_LEASE:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_RELEASE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                diagnostic_snapshot.captured_session_token,
                CAN_PROTOCOL_RESULT_OK
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_SHORT_LEASE:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_INVALID_PARAMETER
            );

            CanProtocolDiagnostic_WriteUint16(
                CAN_CONTROL_LEASE_MIN_DURATION_MS - 1U,
                &active_request.data[5],
                &active_request.data[6]
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LONG_LEASE:
            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_INVALID_PARAMETER
            );

            CanProtocolDiagnostic_WriteUint16(
                CAN_CONTROL_LEASE_MAX_DURATION_MS + 1U,
                &active_request.data[5],
                &active_request.data[6]
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_TIMEOUT_LEASE:
            previous_session_token =
                diagnostic_snapshot.captured_session_token;

            CanProtocolDiagnostic_PrepareBaseRequest(
                CAN_PROTOCOL_COMMAND_ACQUIRE_CONTROL,
                CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
                0U,
                CAN_PROTOCOL_RESULT_OK
            );

            diagnostic_snapshot
                .requested_lease_duration_ms =
                CAN_PROTOCOL_DIAGNOSTIC_TIMEOUT_LEASE_MS;

            CanProtocolDiagnostic_WriteUint16(
                diagnostic_snapshot
                    .requested_lease_duration_ms,
                &active_request.data[5],
                &active_request.data[6]
            );
            break;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_VERIFY_TIMEOUT_RELEASED:
            /*
             * The request is prepared only after the short lease has
             * actually expired.
             */
            diagnostic_phase =
                CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_LEASE_EXPIRY;

            phase_start_tick_ms =
                HAL_GetTick();

            diagnostic_snapshot.expected_result_code =
                CAN_PROTOCOL_RESULT_CONTROL_NOT_OWNED;

            return true;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE:
        case CAN_PROTOCOL_DIAGNOSTIC_TEST_COMPLETE:
        default:
            return false;
    }

    diagnostic_phase =
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_SEND_REQUEST;

    phase_start_tick_ms =
        HAL_GetTick();

    return true;
}

/**
 * @brief Completes the suite with a failure result.
 */
static void CanProtocolDiagnostic_Fail(
    CanProtocolDiagnosticResult result,
    uint8_t actual_result_code
)
{
    diagnostic_snapshot.result =
        result;

    diagnostic_snapshot.failed_test =
        diagnostic_snapshot.current_test;

    diagnostic_snapshot.actual_result_code =
        actual_result_code;

    diagnostic_snapshot.last_duration_ms =
        HAL_GetTick() -
        suite_start_tick_ms;

    diagnostic_phase =
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE;

    CanProtocolDiagnostic_CleanupLease();

    CanProtocolDiagnostic_IncrementCounter(
        &diagnostic_snapshot.completed_suites
    );

    CanProtocolDiagnostic_IncrementCounter(
        &diagnostic_snapshot.failed_suites
    );

    if (result ==
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_TIMEOUT)
    {
        CanProtocolDiagnostic_IncrementCounter(
            &diagnostic_snapshot.timeouts
        );
    }
    else if (result ==
             CAN_PROTOCOL_DIAGNOSTIC_RESULT_SEND_FAILED)
    {
        CanProtocolDiagnostic_IncrementCounter(
            &diagnostic_snapshot.send_failures
        );
    }
    else if (result ==
             CAN_PROTOCOL_DIAGNOSTIC_RESULT_RESPONSE_MISMATCH)
    {
        CanProtocolDiagnostic_IncrementCounter(
            &diagnostic_snapshot.response_mismatches
        );
    }
}

/**
 * @brief Completes the suite successfully.
 */
static void CanProtocolDiagnostic_Pass(void)
{
    CanControlLeaseSnapshot lease_snapshot;

    if (!CanControlLease_GetSnapshot(
            &lease_snapshot) ||
        lease_snapshot.active ||
        !CanProtocolDiagnostic_IsSafeControllerState())
    {
        CanProtocolDiagnostic_Fail(
            CAN_PROTOCOL_DIAGNOSTIC_RESULT_SAFETY_STATE_MISMATCH,
            0xFFU
        );

        return;
    }

    diagnostic_snapshot.result =
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_PASSED;

    diagnostic_snapshot.current_test =
        CAN_PROTOCOL_DIAGNOSTIC_TEST_COMPLETE;

    diagnostic_snapshot.failed_test =
        CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE;

    diagnostic_snapshot.last_duration_ms =
        HAL_GetTick() -
        suite_start_tick_ms;

    diagnostic_phase =
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE;

    CanProtocolDiagnostic_IncrementCounter(
        &diagnostic_snapshot.completed_suites
    );

    CanProtocolDiagnostic_IncrementCounter(
        &diagnostic_snapshot.passed_suites
    );
}

/**
 * @brief Checks whether a protocol state code is defined.
 */
static bool CanProtocolDiagnostic_IsKnownStateCode(
    uint8_t state_code
)
{
    switch (state_code)
    {
        case CAN_PROTOCOL_STATE_INITIALIZING:
        case CAN_PROTOCOL_STATE_STANDBY:
        case CAN_PROTOCOL_STATE_RUNNING:
        case CAN_PROTOCOL_STATE_FAULT:
        case CAN_PROTOCOL_STATE_MAINTENANCE:
        case CAN_PROTOCOL_STATE_BOOTLOADER:
        case CAN_PROTOCOL_STATE_UNKNOWN:
            return true;

        default:
            return false;
    }
}

/**
 * @brief Checks whether a protocol fault code is defined.
 */
static bool CanProtocolDiagnostic_IsKnownFaultCode(
    uint8_t fault_code
)
{
    switch (fault_code)
    {
        case CAN_PROTOCOL_FAULT_NONE:
        case CAN_PROTOCOL_FAULT_DIAGNOSTIC_TEST:
        case CAN_PROTOCOL_FAULT_SAFETY_INPUT:
        case CAN_PROTOCOL_FAULT_ANALOG_UNDERVOLTAGE:
        case CAN_PROTOCOL_FAULT_ANALOG_OVERVOLTAGE:
        case CAN_PROTOCOL_FAULT_COMMUNICATION_TIMEOUT:
        case CAN_PROTOCOL_FAULT_WATCHDOG_RESET:
        case CAN_PROTOCOL_FAULT_INTERNAL_MONITOR:
        case CAN_PROTOCOL_FAULT_CAN_BUS_OFF:
        case CAN_PROTOCOL_FAULT_INTERNAL_UNMAPPED:
        case CAN_PROTOCOL_FAULT_UNKNOWN:
            return true;

        default:
            return false;
    }
}

/**
 * @brief Validates response data for successful commands.
 */
static bool CanProtocolDiagnostic_ValidateSuccessfulResponseData(
    CanProtocolDiagnosticTest test,
    const CanFrame *response
)
{
    uint16_t response_duration_ms;

    if (response == NULL)
    {
        return false;
    }

    switch (test)
    {
        case CAN_PROTOCOL_DIAGNOSTIC_TEST_PING:
            return
                (response->data[5] ==
                 (uint8_t)FIRMWARE_VERSION_MAJOR) &&
                (response->data[6] ==
                 (uint8_t)FIRMWARE_VERSION_MINOR) &&
                (response->data[7] ==
                 (uint8_t)FIRMWARE_VERSION_PATCH);

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS:
            return
                CanProtocolDiagnostic_IsKnownStateCode(
                    response->data[5]
                ) &&
                CanProtocolDiagnostic_IsKnownFaultCode(
                    response->data[6]
                );

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_ANALOG:
            return
                (response->data[7] & 0xF0U) == 0U;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS:
            return
                response->data[5] ==
                CAN_PROTOCOL_DIAGNOSTIC_PAGE_RECEIVED_REQUESTS;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_CONTROL:
        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_DEFAULT_LEASE:
            response_duration_ms =
                CanProtocolDiagnostic_ReadUint16(
                    response->data[6],
                    response->data[7]
                );

            if ((response->data[5] == 0U) ||
                (response_duration_ms !=
                 diagnostic_snapshot
                     .requested_lease_duration_ms) ||
                ((test ==
                  CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_DEFAULT_LEASE) &&
                 (response->data[5] ==
                  previous_session_token)))
            {
                return false;
            }

            diagnostic_snapshot.captured_session_token =
                response->data[5];

            diagnostic_snapshot.captured_lease_duration_ms =
                response_duration_ms;

            return true;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_DUPLICATE_ACQUIRE:
            response_duration_ms =
                CanProtocolDiagnostic_ReadUint16(
                    response->data[6],
                    response->data[7]
                );

            if ((response->data[5] !=
                 diagnostic_snapshot
                     .captured_session_token) ||
                (response_duration_ms !=
                 diagnostic_snapshot
                     .captured_lease_duration_ms))
            {
                return false;
            }

            CanProtocolDiagnostic_IncrementCounter(
                &diagnostic_snapshot
                    .duplicate_responses_validated
            );

            return true;

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_KEEPALIVE:
            response_duration_ms =
                CanProtocolDiagnostic_ReadUint16(
                    response->data[6],
                    response->data[7]
                );

            return
                (response->data[5] ==
                 diagnostic_snapshot
                     .captured_session_token) &&
                (response_duration_ms > 0U) &&
                (response_duration_ms <=
                 diagnostic_snapshot
                     .captured_lease_duration_ms);

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_CONTROL:
        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_DEFAULT_LEASE:
            return
                (response->data[5] == 0U) &&
                (response->data[6] == 0U) &&
                (response->data[7] == 0U);

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_TIMEOUT_LEASE:
            response_duration_ms =
                CanProtocolDiagnostic_ReadUint16(
                    response->data[6],
                    response->data[7]
                );

            if ((response->data[5] == 0U) ||
                (response->data[5] ==
                 previous_session_token) ||
                (response_duration_ms !=
                 CAN_PROTOCOL_DIAGNOSTIC_TIMEOUT_LEASE_MS))
            {
                return false;
            }

            diagnostic_snapshot.captured_session_token =
                response->data[5];

            diagnostic_snapshot.captured_lease_duration_ms =
                response_duration_ms;

            return true;

        default:
            return false;
    }
}

/**
 * @brief Validates command-specific response data.
 */
static bool CanProtocolDiagnostic_ValidateResponseData(
    const CanFrame *response
)
{
    const CanProtocolDiagnosticTest current_test =
        diagnostic_snapshot.current_test;

    if (response == NULL)
    {
        return false;
    }

    if (diagnostic_snapshot.expected_result_code !=
        CAN_PROTOCOL_RESULT_OK)
    {
        const bool response_data_is_zero =
            (response->data[5] == 0U) &&
            (response->data[6] == 0U) &&
            (response->data[7] == 0U);

        if (!response_data_is_zero)
        {
            return false;
        }

        if (current_test ==
            CAN_PROTOCOL_DIAGNOSTIC_TEST_SEQUENCE_CONFLICT)
        {
            CanProtocolDiagnostic_IncrementCounter(
                &diagnostic_snapshot
                    .sequence_conflicts_validated
            );
        }

        if (current_test ==
            CAN_PROTOCOL_DIAGNOSTIC_TEST_VERIFY_TIMEOUT_RELEASED)
        {
            CanProtocolDiagnostic_IncrementCounter(
                &diagnostic_snapshot
                    .lease_timeouts_validated
            );
        }

        return true;
    }

    return
        CanProtocolDiagnostic_ValidateSuccessfulResponseData(
            current_test,
            response
        );
}

/**
 * @brief Validates the complete response to the active request.
 */
static bool CanProtocolDiagnostic_ValidateResponse(
    const CanFrame *response
)
{
    if (response == NULL)
    {
        return false;
    }

    if ((response->id_type !=
         CAN_ID_STANDARD) ||
        (response->id !=
         CanAddressing_GetResponseId()) ||
        (response->data_length !=
         CAN_PROTOCOL_FRAME_LENGTH))
    {
        return false;
    }

    diagnostic_snapshot.actual_result_code =
        response->data[3];

    if ((response->data[0] !=
         CAN_PROTOCOL_VERSION) ||
        (response->data[1] !=
         active_request.data[1]) ||
        (response->data[2] !=
         active_request.data[2]) ||
        (response->data[3] !=
         diagnostic_snapshot.expected_result_code) ||
        (response->data[4] !=
         active_request.data[3]))
    {
        return false;
    }

    return
        CanProtocolDiagnostic_ValidateResponseData(
            response
        );
}

/**
 * @brief Advances to the next test.
 */
static void CanProtocolDiagnostic_Advance(void)
{
    diagnostic_snapshot.completed_test_count++;

    current_test_index++;

    if (current_test_index >=
        CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT)
    {
        CanProtocolDiagnostic_Pass();

        return;
    }

    if (!CanProtocolDiagnostic_PrepareCurrentRequest())
    {
        CanProtocolDiagnostic_Fail(
            CAN_PROTOCOL_DIAGNOSTIC_RESULT_RESPONSE_MISMATCH,
            0xFFU
        );
    }
}

bool CanProtocolDiagnostic_Init(void)
{
    memset(
        &diagnostic_snapshot,
        0,
        sizeof(diagnostic_snapshot)
    );

    memset(
        &active_request,
        0,
        sizeof(active_request)
    );

    memset(
        &original_acquire_request,
        0,
        sizeof(original_acquire_request)
    );

    diagnostic_phase =
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE;

    current_test_index = 0U;

    next_sequence =
        CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE;

    previous_session_token = 0U;
    suite_start_tick_ms = 0U;
    phase_start_tick_ms = 0U;

    diagnostic_snapshot.initialized = true;

    diagnostic_snapshot.result =
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN;

    diagnostic_snapshot.current_test =
        CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE;

    diagnostic_snapshot.failed_test =
        CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE;

    diagnostic_snapshot.total_test_count =
        CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT;

    diagnostic_snapshot.active_client_id =
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID;

    diagnostic_snapshot.competing_client_id =
        CAN_PROTOCOL_DIAGNOSTIC_COMPETING_CLIENT_ID;

    diagnostic_snapshot.actual_result_code =
        0xFFU;

    return true;
}

CanProtocolDiagnosticStartResult CanProtocolDiagnostic_Start(void)
{
    if (!diagnostic_snapshot.initialized)
    {
        return
            CAN_PROTOCOL_DIAGNOSTIC_START_NOT_INITIALIZED;
    }

    if (diagnostic_snapshot.result ==
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING)
    {
        return
            CAN_PROTOCOL_DIAGNOSTIC_START_BUSY;
    }

    if (!CanService_IsReady() ||
        (CanService_GetMode() !=
         CAN_SERVICE_MODE_INTERNAL_LOOPBACK))
    {
        return
            CAN_PROTOCOL_DIAGNOSTIC_START_SERVICE_NOT_READY;
    }

    if (!CanProtocol_IsReady())
    {
        return
            CAN_PROTOCOL_DIAGNOSTIC_START_PROTOCOL_NOT_READY;
    }

    if (!CanProtocolDiagnostic_CheckPreconditions())
    {
        CanProtocolDiagnostic_IncrementCounter(
            &diagnostic_snapshot.precondition_failures
        );

        return
            CAN_PROTOCOL_DIAGNOSTIC_START_PRECONDITION_FAILED;
    }

    diagnostic_snapshot.result =
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING;

    diagnostic_snapshot.current_test =
        CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE;

    diagnostic_snapshot.failed_test =
        CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE;

    diagnostic_snapshot.completed_test_count = 0U;
    diagnostic_snapshot.expected_result_code = 0U;
    diagnostic_snapshot.actual_result_code = 0xFFU;

    diagnostic_snapshot.captured_session_token = 0U;
    diagnostic_snapshot.requested_lease_duration_ms = 0U;
    diagnostic_snapshot.captured_lease_duration_ms = 0U;
    diagnostic_snapshot.last_duration_ms = 0U;

    current_test_index = 0U;

    previous_session_token = 0U;

    memset(
        &active_request,
        0,
        sizeof(active_request)
    );

    memset(
        &original_acquire_request,
        0,
        sizeof(original_acquire_request)
    );

    suite_start_tick_ms =
        HAL_GetTick();

    CanProtocolDiagnostic_IncrementCounter(
        &diagnostic_snapshot.started_suites
    );

    if (!CanProtocolDiagnostic_PrepareCurrentRequest())
    {
        CanProtocolDiagnostic_Fail(
            CAN_PROTOCOL_DIAGNOSTIC_RESULT_RESPONSE_MISMATCH,
            0xFFU
        );
    }

    return
        CAN_PROTOCOL_DIAGNOSTIC_START_STARTED;
}

bool CanProtocolDiagnostic_HandleFrame(
    const CanFrame *frame
)
{
    if (frame == NULL)
    {
        return false;
    }

    if ((frame->id_type !=
         CAN_ID_STANDARD) ||
        (frame->id !=
         CanAddressing_GetResponseId()))
    {
        return false;
    }

    /*
     * The protocol response identifier belongs to this diagnostic in
     * internal-loopback mode.
     */
    if ((diagnostic_snapshot.result !=
         CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING) ||
        (diagnostic_phase !=
         CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_RESPONSE))
    {
        CanProtocolDiagnostic_IncrementCounter(
            &diagnostic_snapshot.unexpected_frames
        );

        return true;
    }

    if (!CanProtocolDiagnostic_ValidateResponse(
            frame))
    {
        const uint8_t actual_result_code =
            (frame->data_length > 3U) ?
                frame->data[3] :
                0xFFU;

        CanProtocolDiagnostic_Fail(
            CAN_PROTOCOL_DIAGNOSTIC_RESULT_RESPONSE_MISMATCH,
            actual_result_code
        );

        return true;
    }

    CanProtocolDiagnostic_Advance();

    return true;
}

void CanProtocolDiagnostic_Process(void)
{
    uint32_t elapsed_time_ms;

    if (!diagnostic_snapshot.initialized ||
        (diagnostic_snapshot.result !=
         CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING))
    {
        return;
    }

    elapsed_time_ms =
        HAL_GetTick() -
        phase_start_tick_ms;

    if (diagnostic_phase ==
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_SEND_REQUEST)
    {
        if (CanService_Send(
                &active_request))
        {
            diagnostic_phase =
                CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_RESPONSE;

            phase_start_tick_ms =
                HAL_GetTick();

            return;
        }

        if (elapsed_time_ms >=
            CAN_PROTOCOL_DIAGNOSTIC_SEND_TIMEOUT_MS)
        {
            CanProtocolDiagnostic_Fail(
                CAN_PROTOCOL_DIAGNOSTIC_RESULT_SEND_FAILED,
                0xFFU
            );
        }

        return;
    }

    if (diagnostic_phase ==
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_RESPONSE)
    {
        if (elapsed_time_ms >=
            CAN_PROTOCOL_DIAGNOSTIC_RESPONSE_TIMEOUT_MS)
        {
            CanProtocolDiagnostic_Fail(
                CAN_PROTOCOL_DIAGNOSTIC_RESULT_TIMEOUT,
                0xFFU
            );
        }

        return;
    }

    if (diagnostic_phase ==
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_LEASE_EXPIRY)
    {
        CanControlLeaseSnapshot lease_snapshot;

        const uint32_t expected_wait_ms =
            (uint32_t)diagnostic_snapshot
                .captured_lease_duration_ms +
            CAN_PROTOCOL_DIAGNOSTIC_EXPIRY_GUARD_MS;

        const uint32_t failure_wait_ms =
            expected_wait_ms +
            CAN_PROTOCOL_DIAGNOSTIC_EXPIRY_FAILURE_MS;

        if (elapsed_time_ms <
            expected_wait_ms)
        {
            return;
        }

        if (!CanControlLease_GetSnapshot(
                &lease_snapshot))
        {
            CanProtocolDiagnostic_Fail(
                CAN_PROTOCOL_DIAGNOSTIC_RESULT_SAFETY_STATE_MISMATCH,
                0xFFU
            );

            return;
        }

        if (lease_snapshot.active)
        {
            if (elapsed_time_ms >=
                failure_wait_ms)
            {
                CanProtocolDiagnostic_Fail(
                    CAN_PROTOCOL_DIAGNOSTIC_RESULT_SAFETY_STATE_MISMATCH,
                    0xFFU
                );
            }

            return;
        }

        if (!CanProtocolDiagnostic_IsSafeControllerState())
        {
            CanProtocolDiagnostic_Fail(
                CAN_PROTOCOL_DIAGNOSTIC_RESULT_SAFETY_STATE_MISMATCH,
                0xFFU
            );

            return;
        }

        CanProtocolDiagnostic_PrepareTimeoutVerificationRequest();
    }
}

bool CanProtocolDiagnostic_IsPending(void)
{
    return
        diagnostic_snapshot.initialized &&
        (diagnostic_snapshot.result ==
         CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING);
}

bool CanProtocolDiagnostic_GetSnapshot(
    CanProtocolDiagnosticSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot =
        diagnostic_snapshot;

    return true;
}

const char *CanProtocolDiagnostic_StartResultToString(
    CanProtocolDiagnosticStartResult result
)
{
    switch (result)
    {
        case CAN_PROTOCOL_DIAGNOSTIC_START_STARTED:
            return "STARTED";

        case CAN_PROTOCOL_DIAGNOSTIC_START_NOT_INITIALIZED:
            return "NOT INITIALIZED";

        case CAN_PROTOCOL_DIAGNOSTIC_START_BUSY:
            return "BUSY";

        case CAN_PROTOCOL_DIAGNOSTIC_START_SERVICE_NOT_READY:
            return "SERVICE NOT READY";

        case CAN_PROTOCOL_DIAGNOSTIC_START_PROTOCOL_NOT_READY:
            return "PROTOCOL NOT READY";

        case CAN_PROTOCOL_DIAGNOSTIC_START_PRECONDITION_FAILED:
            return "PRECONDITION FAILED";

        default:
            return "UNKNOWN START RESULT";
    }
}

const char *CanProtocolDiagnostic_ResultToString(
    CanProtocolDiagnosticResult result
)
{
    switch (result)
    {
        case CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN:
            return "NOT RUN";

        case CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING:
            return "PENDING";

        case CAN_PROTOCOL_DIAGNOSTIC_RESULT_PASSED:
            return "PASS";

        case CAN_PROTOCOL_DIAGNOSTIC_RESULT_TIMEOUT:
            return "FAIL TIMEOUT";

        case CAN_PROTOCOL_DIAGNOSTIC_RESULT_RESPONSE_MISMATCH:
            return "FAIL RESPONSE MISMATCH";

        case CAN_PROTOCOL_DIAGNOSTIC_RESULT_SEND_FAILED:
            return "FAIL SEND";

        case CAN_PROTOCOL_DIAGNOSTIC_RESULT_SAFETY_STATE_MISMATCH:
            return "FAIL SAFETY STATE";

        default:
            return "UNKNOWN RESULT";
    }
}

const char *CanProtocolDiagnostic_TestToString(
    CanProtocolDiagnosticTest test
)
{
    switch (test)
    {
        case CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE:
            return "NONE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_PING:
            return "PING";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS:
            return "GET_STATUS";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS_RATE_LIMITED:
            return "GET_STATUS_RATE_LIMITED";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_ANALOG:
            return "GET_ANALOG";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS:
            return "GET_DIAGNOSTICS";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS_RATE_LIMITED:
            return "GET_DIAGNOSTICS_RATE_LIMITED";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_VERSION:
            return "INVALID_VERSION";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LENGTH:
            return "INVALID_LENGTH";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_CLIENT_ID:
            return "INVALID_CLIENT_ID";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_UNSUPPORTED_COMMAND:
            return "UNSUPPORTED_COMMAND";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RESERVED_FIELD:
            return "RESERVED_FIELD";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_CONTROL:
            return "ACQUIRE_CONTROL";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_DUPLICATE_ACQUIRE:
            return "DUPLICATE_ACQUIRE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_SEQUENCE_CONFLICT:
            return "SEQUENCE_CONFLICT";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_SECOND_CLIENT_BUSY:
            return "SECOND_CLIENT_BUSY";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_TOKEN_KEEPALIVE:
            return "INVALID_TOKEN_KEEPALIVE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_KEEPALIVE:
            return "KEEPALIVE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_CONTROL:
            return "RELEASE_CONTROL";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_KEEPALIVE_AFTER_RELEASE:
            return "KEEPALIVE_AFTER_RELEASE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_DEFAULT_LEASE:
            return "ACQUIRE_DEFAULT_LEASE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_RELEASE_DEFAULT_LEASE:
            return "RELEASE_DEFAULT_LEASE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_SHORT_LEASE:
            return "INVALID_SHORT_LEASE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LONG_LEASE:
            return "INVALID_LONG_LEASE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_ACQUIRE_TIMEOUT_LEASE:
            return "ACQUIRE_TIMEOUT_LEASE";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_VERIFY_TIMEOUT_RELEASED:
            return "VERIFY_TIMEOUT_RELEASED";

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_COMPLETE:
            return "COMPLETE";

        default:
            return "UNKNOWN TEST";
    }
}
