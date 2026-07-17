/**
 * @file can_protocol_diagnostic.h
 * @brief Provides a safe non-blocking CAN protocol integration diagnostic.
 */

#ifndef CAN_PROTOCOL_DIAGNOSTIC_H
#define CAN_PROTOCOL_DIAGNOSTIC_H

#include <stdbool.h>
#include <stdint.h>

#include "can_service.h"

/**
 * @brief Result of attempting to start the protocol diagnostic suite.
 */
typedef enum
{
    CAN_PROTOCOL_DIAGNOSTIC_START_STARTED = 0,
    CAN_PROTOCOL_DIAGNOSTIC_START_NOT_INITIALIZED,
    CAN_PROTOCOL_DIAGNOSTIC_START_BUSY,
    CAN_PROTOCOL_DIAGNOSTIC_START_SERVICE_NOT_READY,
    CAN_PROTOCOL_DIAGNOSTIC_START_PROTOCOL_NOT_READY,
    CAN_PROTOCOL_DIAGNOSTIC_START_PRECONDITION_FAILED
} CanProtocolDiagnosticStartResult;

/**
 * @brief Final or current result of the most recent diagnostic suite.
 */
typedef enum
{
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN = 0,
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING,
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_PASSED,
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_TIMEOUT,
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_RESPONSE_MISMATCH,
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_SEND_FAILED,
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_SAFETY_STATE_MISMATCH
} CanProtocolDiagnosticResult;

/**
 * @brief Test cases executed by the complete safe protocol suite.
 *
 * State-changing RUN, PWM, and fault-clear tests are intentionally excluded
 * from this on-target diagnostic. Those operations require either mocked
 * dependencies or a hardware-in-the-loop maintenance interlock.
 */
typedef enum
{
    CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE = 0,

    /*
     * Phase-1 framing and validation tests.
     */
    CAN_PROTOCOL_DIAGNOSTIC_TEST_PING,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_VERSION,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LENGTH,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_CLIENT_ID,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_UNSUPPORTED_COMMAND,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_RESERVED_FIELD,

    /*
     * Phase-3 read-only telemetry query tests.
     */
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS_RATE_LIMITED,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_ANALOG,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_DIAGNOSTICS_RATE_LIMITED,

    /*
     * Phase-2 control-lease and reliability tests.
     */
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
    CAN_PROTOCOL_DIAGNOSTIC_TEST_VERIFY_TIMEOUT_RELEASED,

    CAN_PROTOCOL_DIAGNOSTIC_TEST_COMPLETE
} CanProtocolDiagnosticTest;

/**
 * @brief Read-only snapshot of diagnostic execution and statistics.
 */
typedef struct
{
    bool initialized;

    CanProtocolDiagnosticResult result;
    CanProtocolDiagnosticTest current_test;
    CanProtocolDiagnosticTest failed_test;

    uint8_t completed_test_count;
    uint8_t total_test_count;

    uint8_t expected_result_code;
    uint8_t actual_result_code;

    uint8_t active_client_id;
    uint8_t competing_client_id;
    uint8_t captured_session_token;

    uint16_t requested_lease_duration_ms;
    uint16_t captured_lease_duration_ms;

    uint32_t started_suites;
    uint32_t completed_suites;
    uint32_t passed_suites;
    uint32_t failed_suites;

    uint32_t precondition_failures;
    uint32_t unexpected_frames;
    uint32_t response_mismatches;
    uint32_t send_failures;
    uint32_t timeouts;

    uint32_t duplicate_responses_validated;
    uint32_t sequence_conflicts_validated;
    uint32_t lease_timeouts_validated;

    uint32_t last_duration_ms;
} CanProtocolDiagnosticSnapshot;

/**
 * @brief Initializes the CAN protocol diagnostic module.
 *
 * Initialization clears runtime diagnostic state and does not transmit
 * frames, acquire control, change controller state, or modify outputs.
 *
 * @return true when initialization completed successfully.
 */
bool CanProtocolDiagnostic_Init(void);

/**
 * @brief Starts the complete safe non-blocking protocol diagnostic suite.
 *
 * Start is accepted only when:
 *
 * - CanService is ready
 * - CanProtocol is ready
 * - no previous suite is active
 * - the controller is in STANDBY
 * - no control lease is active
 * - requested and applied PWM duty are both zero
 *
 * The suite validates framing, result codes, exclusive ownership, session
 * tokens, duplicate suppression, sequence conflicts, release behavior, and
 * lease expiration without entering RUNNING or energizing PWM.
 *
 * @return Detailed result of the start request.
 */
CanProtocolDiagnosticStartResult CanProtocolDiagnostic_Start(void);

/**
 * @brief Handles one response frame routed by CanDispatcher.
 *
 * This function never reads directly from the CAN receive FIFO.
 *
 * @param frame Received CAN frame.
 *
 * @return true when the frame belongs to this diagnostic;
 *         otherwise false.
 */
bool CanProtocolDiagnostic_HandleFrame(
    const CanFrame *frame
);

/**
 * @brief Executes request transmission, timeout waiting, and suite progress.
 *
 * Processing is non-blocking. At most one transmission attempt or one
 * state transition is performed during each call.
 */
void CanProtocolDiagnostic_Process(void);

/**
 * @brief Reports whether the diagnostic suite is active.
 *
 * @return true while a suite is pending; otherwise false.
 */
bool CanProtocolDiagnostic_IsPending(void);

/**
 * @brief Copies the current diagnostic state and counters.
 *
 * @param snapshot Destination for the diagnostic snapshot.
 *
 * @return true when copied; false when snapshot is NULL.
 */
bool CanProtocolDiagnostic_GetSnapshot(
    CanProtocolDiagnosticSnapshot *snapshot
);

/**
 * @brief Converts a start result into diagnostic text.
 *
 * @param result Start result to convert.
 *
 * @return Constant null-terminated diagnostic string.
 */
const char *CanProtocolDiagnostic_StartResultToString(
    CanProtocolDiagnosticStartResult result
);

/**
 * @brief Converts a suite result into diagnostic text.
 *
 * @param result Suite result to convert.
 *
 * @return Constant null-terminated diagnostic string.
 */
const char *CanProtocolDiagnostic_ResultToString(
    CanProtocolDiagnosticResult result
);

/**
 * @brief Converts a test identifier into diagnostic text.
 *
 * @param test Test identifier to convert.
 *
 * @return Constant null-terminated diagnostic string.
 */
const char *CanProtocolDiagnostic_TestToString(
    CanProtocolDiagnosticTest test
);

#endif /* CAN_PROTOCOL_DIAGNOSTIC_H */
