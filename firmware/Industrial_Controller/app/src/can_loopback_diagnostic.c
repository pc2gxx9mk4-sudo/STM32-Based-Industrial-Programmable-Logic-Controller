/**
 * @file can_loopback_diagnostic.c
 * @brief Implements non-blocking CAN internal-loopback diagnostics.
 */

#include "can_loopback_diagnostic.h"

#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * @brief Standard CAN identifier reserved for the loopback diagnostic.
 *
 * This identifier is outside the application-protocol identifier blocks.
 * Production firmware running CAN in normal mode shall disable this
 * diagnostic or ensure the identifier cannot conflict with other nodes.
 */
#define CAN_LOOPBACK_DIAGNOSTIC_ID          0x321U

/**
 * @brief Maximum time allowed for receiving the looped-back frame.
 */
#define CAN_LOOPBACK_DIAGNOSTIC_TIMEOUT_MS  100U

/**
 * @brief Known data pattern used to verify payload integrity.
 */
static const uint8_t loopback_payload[] =
{
    0x43U, /* ASCII 'C' */
    0x41U, /* ASCII 'A' */
    0x4EU, /* ASCII 'N' */
    0x01U
};

/*
 * Prevent a future payload edit from exceeding the Classic CAN payload
 * supported by CanService.
 */
_Static_assert(
    sizeof(loopback_payload) <=
        CAN_SERVICE_MAX_DATA_LENGTH,
    "CAN loopback diagnostic payload exceeds Classic CAN capacity"
);

/**
 * @brief Internal diagnostic state and counters.
 */
static CanLoopbackDiagnosticSnapshot diagnostic_snapshot;

/**
 * @brief Tick captured after the test frame was accepted for transmission.
 */
static uint32_t test_start_tick_ms = 0U;

/**
 * @brief Increments one diagnostic counter without allowing wraparound.
 *
 * Saturating counters preserve evidence that an event occurred instead of
 * silently returning to zero after unsigned integer overflow.
 *
 * @param counter Counter to increment.
 */
static void CanLoopbackDiagnostic_IncrementCounter(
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
 * @brief Completes a pending loopback diagnostic.
 *
 * @param result Final result of the diagnostic.
 * @param duration_ms Elapsed diagnostic time in milliseconds.
 */
static void CanLoopbackDiagnostic_Complete(
    CanLoopbackResult result,
    uint32_t duration_ms
)
{
    diagnostic_snapshot.result =
        result;

    diagnostic_snapshot.last_duration_ms =
        duration_ms;

    CanLoopbackDiagnostic_IncrementCounter(
        &diagnostic_snapshot.completed_tests
    );

    if (result ==
        CAN_LOOPBACK_RESULT_PASSED)
    {
        CanLoopbackDiagnostic_IncrementCounter(
            &diagnostic_snapshot.passed_tests
        );
    }
    else
    {
        CanLoopbackDiagnostic_IncrementCounter(
            &diagnostic_snapshot.failed_tests
        );
    }
}

bool CanLoopbackDiagnostic_Init(void)
{
    /*
     * Clear the complete structure to guarantee deterministic startup
     * state and prevent stale diagnostic information after reinitialization.
     */
    memset(
        &diagnostic_snapshot,
        0,
        sizeof(diagnostic_snapshot)
    );

    test_start_tick_ms = 0U;

    diagnostic_snapshot.initialized =
        true;

    diagnostic_snapshot.result =
        CAN_LOOPBACK_RESULT_NOT_RUN;

    return true;
}

CanLoopbackStartResult CanLoopbackDiagnostic_Start(void)
{
    CanFrame frame = {0};

    if (!diagnostic_snapshot.initialized)
    {
        return
            CAN_LOOPBACK_START_NOT_INITIALIZED;
    }

    if (diagnostic_snapshot.result ==
        CAN_LOOPBACK_RESULT_PENDING)
    {
        return
            CAN_LOOPBACK_START_BUSY;
    }

    if (!CanService_IsReady() ||
        (CanService_GetMode() !=
         CAN_SERVICE_MODE_INTERNAL_LOOPBACK))
    {
        return
            CAN_LOOPBACK_START_SERVICE_NOT_READY;
    }

    /*
     * A start request that reaches transmission is counted even when the
     * transport rejects the frame. This keeps completed and failed test
     * statistics internally consistent.
     */
    CanLoopbackDiagnostic_IncrementCounter(
        &diagnostic_snapshot.started_tests
    );

    diagnostic_snapshot.last_duration_ms =
        0U;

    frame.id =
        CAN_LOOPBACK_DIAGNOSTIC_ID;

    frame.id_type =
        CAN_ID_STANDARD;

    frame.data_length =
        (uint8_t)sizeof(loopback_payload);

    memcpy(
        frame.data,
        loopback_payload,
        sizeof(loopback_payload)
    );

    if (!CanService_Send(
            &frame))
    {
        CanLoopbackDiagnostic_Complete(
            CAN_LOOPBACK_RESULT_SEND_FAILED,
            0U
        );

        return
            CAN_LOOPBACK_START_SEND_FAILED;
    }

    /*
     * Capture the start time only after CanService accepts the frame for
     * transmission.
     */
    test_start_tick_ms =
        HAL_GetTick();

    diagnostic_snapshot.result =
        CAN_LOOPBACK_RESULT_PENDING;

    return
        CAN_LOOPBACK_START_STARTED;
}

bool CanLoopbackDiagnostic_HandleFrame(
    const CanFrame *frame
)
{
    bool length_matches;
    bool payload_matches;
    uint32_t elapsed_time_ms;

    if (frame == NULL)
    {
        return false;
    }

    /*
     * Only standard frames using the dedicated diagnostic identifier
     * belong to this module.
     */
    if ((frame->id_type !=
         CAN_ID_STANDARD) ||
        (frame->id !=
         CAN_LOOPBACK_DIAGNOSTIC_ID))
    {
        return false;
    }

    /*
     * The diagnostic identifier belongs to this module even when no test
     * is pending. Claiming it prevents the frame from being interpreted
     * as an application-protocol request.
     */
    if (diagnostic_snapshot.result !=
        CAN_LOOPBACK_RESULT_PENDING)
    {
        CanLoopbackDiagnostic_IncrementCounter(
            &diagnostic_snapshot.unexpected_frames
        );

        return true;
    }

    length_matches =
        frame->data_length ==
        (uint8_t)sizeof(loopback_payload);

    payload_matches =
        length_matches &&
        (memcmp(
            frame->data,
            loopback_payload,
            sizeof(loopback_payload)
        ) == 0);

    /*
     * Unsigned subtraction remains valid when HAL_GetTick() wraps around.
     */
    elapsed_time_ms =
        HAL_GetTick() -
        test_start_tick_ms;

    if (payload_matches)
    {
        CanLoopbackDiagnostic_Complete(
            CAN_LOOPBACK_RESULT_PASSED,
            elapsed_time_ms
        );
    }
    else
    {
        CanLoopbackDiagnostic_Complete(
            CAN_LOOPBACK_RESULT_FRAME_MISMATCH,
            elapsed_time_ms
        );
    }

    return true;
}

void CanLoopbackDiagnostic_Process(void)
{
    uint32_t elapsed_time_ms;

    if (!diagnostic_snapshot.initialized ||
        (diagnostic_snapshot.result !=
         CAN_LOOPBACK_RESULT_PENDING))
    {
        return;
    }

    elapsed_time_ms =
        HAL_GetTick() -
        test_start_tick_ms;

    if (elapsed_time_ms <
        CAN_LOOPBACK_DIAGNOSTIC_TIMEOUT_MS)
    {
        return;
    }

    CanLoopbackDiagnostic_Complete(
        CAN_LOOPBACK_RESULT_TIMEOUT,
        elapsed_time_ms
    );
}

bool CanLoopbackDiagnostic_IsPending(void)
{
    return
        diagnostic_snapshot.initialized &&
        (diagnostic_snapshot.result ==
         CAN_LOOPBACK_RESULT_PENDING);
}

bool CanLoopbackDiagnostic_GetSnapshot(
    CanLoopbackDiagnosticSnapshot *snapshot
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

const char *CanLoopbackDiagnostic_StartResultToString(
    CanLoopbackStartResult result
)
{
    switch (result)
    {
        case CAN_LOOPBACK_START_STARTED:
            return "STARTED";

        case CAN_LOOPBACK_START_NOT_INITIALIZED:
            return "NOT INITIALIZED";

        case CAN_LOOPBACK_START_BUSY:
            return "BUSY";

        case CAN_LOOPBACK_START_SERVICE_NOT_READY:
            return "SERVICE NOT READY";

        case CAN_LOOPBACK_START_SEND_FAILED:
            return "SEND FAILED";

        default:
            return "UNKNOWN START RESULT";
    }
}

const char *CanLoopbackDiagnostic_ResultToString(
    CanLoopbackResult result
)
{
    switch (result)
    {
        case CAN_LOOPBACK_RESULT_NOT_RUN:
            return "NOT RUN";

        case CAN_LOOPBACK_RESULT_PENDING:
            return "PENDING";

        case CAN_LOOPBACK_RESULT_PASSED:
            return "PASS";

        case CAN_LOOPBACK_RESULT_TIMEOUT:
            return "FAIL TIMEOUT";

        case CAN_LOOPBACK_RESULT_FRAME_MISMATCH:
            return "FAIL FRAME MISMATCH";

        case CAN_LOOPBACK_RESULT_SEND_FAILED:
            return "FAIL SEND";

        default:
            return "UNKNOWN RESULT";
    }
}
