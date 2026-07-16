/**
 * @file can_protocol_diagnostic.h
 * @brief Provides a non-blocking CAN protocol integration diagnostic suite.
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
    CAN_PROTOCOL_DIAGNOSTIC_START_PROTOCOL_NOT_READY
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
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_SEND_FAILED
} CanProtocolDiagnosticResult;

/**
 * @brief Test cases executed by the Phase-1 protocol diagnostic suite.
 */
typedef enum
{
    CAN_PROTOCOL_DIAGNOSTIC_TEST_NONE = 0,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_PING,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_VERSION,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LENGTH,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_CLIENT_ID,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_UNSUPPORTED_COMMAND,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_RESERVED_FIELD,
    CAN_PROTOCOL_DIAGNOSTIC_TEST_COMPLETE
} CanProtocolDiagnosticTest;

/**
 * @brief Read-only snapshot of protocol diagnostic state and statistics.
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

    uint32_t started_suites;
    uint32_t completed_suites;
    uint32_t passed_suites;
    uint32_t failed_suites;
    uint32_t unexpected_frames;
    uint32_t response_mismatches;
    uint32_t send_failures;
    uint32_t timeouts;

    uint32_t last_duration_ms;
} CanProtocolDiagnosticSnapshot;

/**
 * @brief Initializes the CAN protocol diagnostic module.
 *
 * Initialization clears all runtime diagnostic state and does not transmit
 * any CAN frame.
 *
 * @return true when initialization completed successfully.
 */
bool CanProtocolDiagnostic_Init(void);

/**
 * @brief Starts the complete non-blocking Phase-1 protocol test suite.
 *
 * The suite verifies PING, GET_STATUS, protocol-version validation,
 * payload-length validation, client-ID validation, unsupported-command
 * rejection, and reserved-field validation.
 *
 * @return Detailed result of the start request.
 */
CanProtocolDiagnosticStartResult CanProtocolDiagnostic_Start(void);

/**
 * @brief Handles one CAN frame routed by CanDispatcher.
 *
 * This function never reads directly from the CAN receive FIFO.
 *
 * @param frame Received CAN frame.
 *
 * @return true when the frame belongs to the protocol diagnostic;
 *         otherwise false.
 */
bool CanProtocolDiagnostic_HandleFrame(
    const CanFrame *frame
);

/**
 * @brief Executes non-blocking send retry and response-timeout processing.
 *
 * This function shall be called repeatedly from the main application loop.
 */
void CanProtocolDiagnostic_Process(void);

/**
 * @brief Reports whether the protocol diagnostic suite is active.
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
 */
const char *CanProtocolDiagnostic_StartResultToString(
    CanProtocolDiagnosticStartResult result
);

/**
 * @brief Converts a suite result into diagnostic text.
 */
const char *CanProtocolDiagnostic_ResultToString(
    CanProtocolDiagnosticResult result
);

/**
 * @brief Converts a test identifier into diagnostic text.
 */
const char *CanProtocolDiagnostic_TestToString(
    CanProtocolDiagnosticTest test
);

#endif /* CAN_PROTOCOL_DIAGNOSTIC_H */
