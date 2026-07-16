/**
 * @file can_protocol_diagnostic.c
 * @brief Implements the non-blocking CAN protocol integration diagnostic.
 */

#include "can_protocol_diagnostic.h"

#include "can_protocol.h"
#include "can_protocol_definition.h"
#include "firmware_version.h"

#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * @brief Maximum time allowed for one request to enter a CAN TX mailbox.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_SEND_TIMEOUT_MS      50U

/**
 * @brief Maximum time allowed for one command response.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_RESPONSE_TIMEOUT_MS  100U

/**
 * @brief Nonzero client identifier used by valid diagnostic requests.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID            0x5AU

/**
 * @brief Initial sequence value used by the diagnostic suite.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE     0xA0U

/**
 * @brief Number of Phase-1 protocol tests.
 */
#define CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT           7U

/**
 * @brief Internal diagnostic execution phases.
 */
typedef enum
{
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE = 0,
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_SEND_REQUEST,
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_RESPONSE
} CanProtocolDiagnosticPhase;

/**
 * @brief Immutable description of one protocol test case.
 */
typedef struct
{
    CanProtocolDiagnosticTest test;
    uint8_t data_length;
    uint8_t version;
    uint8_t opcode;
    uint8_t client_id;
    uint8_t parameter_0;
    uint8_t parameter_1;
    uint8_t parameter_2;
    uint8_t parameter_3;
    CanProtocolResult expected_result;
} CanProtocolDiagnosticTestCase;

/**
 * @brief Phase-1 protocol integration test definitions.
 */
static const CanProtocolDiagnosticTestCase test_cases[] =
{
    {
        CAN_PROTOCOL_DIAGNOSTIC_TEST_PING,
        CAN_PROTOCOL_FRAME_LENGTH,
        CAN_PROTOCOL_VERSION,
        CAN_PROTOCOL_COMMAND_PING,
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
        0U,
        0U,
        0U,
        0U,
        CAN_PROTOCOL_RESULT_OK
    },
    {
        CAN_PROTOCOL_DIAGNOSTIC_TEST_GET_STATUS,
        CAN_PROTOCOL_FRAME_LENGTH,
        CAN_PROTOCOL_VERSION,
        CAN_PROTOCOL_COMMAND_GET_STATUS,
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
        0U,
        0U,
        0U,
        0U,
        CAN_PROTOCOL_RESULT_OK
    },
    {
        CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_VERSION,
        CAN_PROTOCOL_FRAME_LENGTH,
        0x20U,
        CAN_PROTOCOL_COMMAND_PING,
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
        0U,
        0U,
        0U,
        0U,
        CAN_PROTOCOL_RESULT_INVALID_VERSION
    },
    {
        CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_LENGTH,
        7U,
        CAN_PROTOCOL_VERSION,
        CAN_PROTOCOL_COMMAND_PING,
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
        0U,
        0U,
        0U,
        0U,
        CAN_PROTOCOL_RESULT_INVALID_LENGTH
    },
    {
        CAN_PROTOCOL_DIAGNOSTIC_TEST_INVALID_CLIENT_ID,
        CAN_PROTOCOL_FRAME_LENGTH,
        CAN_PROTOCOL_VERSION,
        CAN_PROTOCOL_COMMAND_PING,
        0U,
        0U,
        0U,
        0U,
        0U,
        CAN_PROTOCOL_RESULT_INVALID_PARAMETER
    },
    {
        CAN_PROTOCOL_DIAGNOSTIC_TEST_UNSUPPORTED_COMMAND,
        CAN_PROTOCOL_FRAME_LENGTH,
        CAN_PROTOCOL_VERSION,
        0x7FU,
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
        0U,
        0U,
        0U,
        0U,
        CAN_PROTOCOL_RESULT_UNSUPPORTED_COMMAND
    },
    {
        CAN_PROTOCOL_DIAGNOSTIC_TEST_RESERVED_FIELD,
        CAN_PROTOCOL_FRAME_LENGTH,
        CAN_PROTOCOL_VERSION,
        CAN_PROTOCOL_COMMAND_GET_STATUS,
        CAN_PROTOCOL_DIAGNOSTIC_CLIENT_ID,
        1U,
        0U,
        0U,
        0U,
        CAN_PROTOCOL_RESULT_RESERVED_FIELD_NONZERO
    }
};

_Static_assert(
    (sizeof(test_cases) / sizeof(test_cases[0])) ==
        CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT,
    "CAN protocol diagnostic test-count mismatch"
);

/**
 * @brief Current diagnostic state and statistics.
 */
static CanProtocolDiagnosticSnapshot diagnostic_snapshot;

/**
 * @brief Current internal execution phase.
 */
static CanProtocolDiagnosticPhase diagnostic_phase =
    CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE;

/**
 * @brief Zero-based index into test_cases.
 */
static uint8_t current_test_index = 0U;

/**
 * @brief Sequence number assigned to the active request.
 */
static uint8_t active_sequence =
    CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE;

/**
 * @brief Sequence number assigned to the next prepared request.
 */
static uint8_t next_sequence =
    CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE;

/**
 * @brief Request frame retained while transmission is retried.
 */
static CanFrame active_request;

/**
 * @brief Tick captured when the complete suite started.
 */
static uint32_t suite_start_tick_ms = 0U;

/**
 * @brief Tick captured when the current execution phase started.
 */
static uint32_t phase_start_tick_ms = 0U;

/**
 * @brief Increments one counter without allowing wraparound.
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
 * @brief Returns the currently active immutable test description.
 */
static const CanProtocolDiagnosticTestCase *
CanProtocolDiagnostic_GetCurrentTestCase(void)
{
    if (current_test_index >=
        CAN_PROTOCOL_DIAGNOSTIC_TEST_COUNT)
    {
        return NULL;
    }

    return &test_cases[current_test_index];
}

/**
 * @brief Prepares the request frame for the current test case.
 */
static bool CanProtocolDiagnostic_PrepareCurrentRequest(void)
{
    const CanProtocolDiagnosticTestCase *test_case =
        CanProtocolDiagnostic_GetCurrentTestCase();

    if (test_case == NULL)
    {
        return false;
    }

    memset(
        &active_request,
        0,
        sizeof(active_request)
    );

    active_sequence =
        next_sequence;

    next_sequence++;

    active_request.id =
        CAN_PROTOCOL_REQUEST_ID;

    active_request.id_type =
        CAN_ID_STANDARD;

    active_request.data_length =
        test_case->data_length;

    active_request.data[0] =
        test_case->version;

    active_request.data[1] =
        active_sequence;

    active_request.data[2] =
        test_case->opcode;

    active_request.data[3] =
        test_case->client_id;

    active_request.data[4] =
        test_case->parameter_0;

    active_request.data[5] =
        test_case->parameter_1;

    active_request.data[6] =
        test_case->parameter_2;

    active_request.data[7] =
        test_case->parameter_3;

    diagnostic_snapshot.current_test =
        test_case->test;

    diagnostic_snapshot.expected_result_code =
        (uint8_t)test_case->expected_result;

    diagnostic_snapshot.actual_result_code =
        0xFFU;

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
 * @brief Completes the entire suite successfully.
 */
static void CanProtocolDiagnostic_Pass(void)
{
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
 * @brief Checks whether a protocol state byte is defined.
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
 * @brief Checks whether a protocol fault byte is defined.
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
 * @brief Validates command-specific response data.
 */
static bool CanProtocolDiagnostic_ValidateResponseData(
    const CanProtocolDiagnosticTestCase *test_case,
    const CanFrame *response
)
{
    if ((test_case == NULL) ||
        (response == NULL))
    {
        return false;
    }

    if (test_case->expected_result !=
        CAN_PROTOCOL_RESULT_OK)
    {
        return
            (response->data[5] == 0U) &&
            (response->data[6] == 0U) &&
            (response->data[7] == 0U);
    }

    switch (test_case->test)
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
                ) &&
                ((response->data[7] & 0xF0U) == 0U);

        default:
            return false;
    }
}

/**
 * @brief Validates the complete active-test response.
 */
static bool CanProtocolDiagnostic_ValidateResponse(
    const CanFrame *response
)
{
    const CanProtocolDiagnosticTestCase *test_case =
        CanProtocolDiagnostic_GetCurrentTestCase();

    if ((test_case == NULL) ||
        (response == NULL))
    {
        return false;
    }

    if ((response->id_type !=
         CAN_ID_STANDARD) ||
        (response->id !=
         CAN_PROTOCOL_RESPONSE_ID) ||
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
         active_sequence) ||
        (response->data[2] !=
         test_case->opcode) ||
        (response->data[3] !=
         (uint8_t)test_case->expected_result) ||
        (response->data[4] !=
         test_case->client_id))
    {
        return false;
    }

    return CanProtocolDiagnostic_ValidateResponseData(
        test_case,
        response
    );
}

/**
 * @brief Advances to the next test after one successful response.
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

    diagnostic_phase =
        CAN_PROTOCOL_DIAGNOSTIC_PHASE_IDLE;

    current_test_index = 0U;
    active_sequence =
        CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE;
    next_sequence =
        CAN_PROTOCOL_DIAGNOSTIC_INITIAL_SEQUENCE;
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

    if (!CanService_IsReady())
    {
        return
            CAN_PROTOCOL_DIAGNOSTIC_START_SERVICE_NOT_READY;
    }

    if (!CanProtocol_IsReady())
    {
        return
            CAN_PROTOCOL_DIAGNOSTIC_START_PROTOCOL_NOT_READY;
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
    diagnostic_snapshot.last_duration_ms = 0U;

    current_test_index = 0U;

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

        return
            CAN_PROTOCOL_DIAGNOSTIC_START_STARTED;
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
         CAN_PROTOCOL_RESPONSE_ID))
    {
        return false;
    }

    /*
     * The response identifier belongs to this diagnostic in internal
     * loopback mode. Claim unexpected responses so they cannot be counted
     * as unrelated application traffic.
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

    if ((diagnostic_phase ==
         CAN_PROTOCOL_DIAGNOSTIC_PHASE_WAIT_RESPONSE) &&
        (elapsed_time_ms >=
         CAN_PROTOCOL_DIAGNOSTIC_RESPONSE_TIMEOUT_MS))
    {
        CanProtocolDiagnostic_Fail(
            CAN_PROTOCOL_DIAGNOSTIC_RESULT_TIMEOUT,
            0xFFU
        );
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

        case CAN_PROTOCOL_DIAGNOSTIC_TEST_COMPLETE:
            return "COMPLETE";

        default:
            return "UNKNOWN TEST";
    }
}
