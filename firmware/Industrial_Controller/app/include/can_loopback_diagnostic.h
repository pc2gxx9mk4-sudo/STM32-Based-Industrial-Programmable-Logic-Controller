/**
 * @file can_loopback_diagnostic.h
 * @brief Provides non-blocking CAN internal-loopback diagnostics.
 */

#ifndef CAN_LOOPBACK_DIAGNOSTIC_H
#define CAN_LOOPBACK_DIAGNOSTIC_H

#include <stdbool.h>
#include <stdint.h>

#include "can_service.h"

/**
 * @brief Result of attempting to start a CAN loopback diagnostic.
 */
typedef enum
{
    CAN_LOOPBACK_START_STARTED = 0,
    CAN_LOOPBACK_START_NOT_INITIALIZED,
    CAN_LOOPBACK_START_BUSY,
    CAN_LOOPBACK_START_SERVICE_NOT_READY,
    CAN_LOOPBACK_START_SEND_FAILED
} CanLoopbackStartResult;

/**
 * @brief Current or final state of the most recent loopback diagnostic.
 */
typedef enum
{
    CAN_LOOPBACK_RESULT_NOT_RUN = 0,
    CAN_LOOPBACK_RESULT_PENDING,
    CAN_LOOPBACK_RESULT_PASSED,
    CAN_LOOPBACK_RESULT_TIMEOUT,
    CAN_LOOPBACK_RESULT_FRAME_MISMATCH,
    CAN_LOOPBACK_RESULT_SEND_FAILED
} CanLoopbackResult;

/**
 * @brief Read-only snapshot of CAN loopback diagnostic information.
 */
typedef struct
{
    bool initialized;
    CanLoopbackResult result;

    uint32_t started_tests;
    uint32_t completed_tests;
    uint32_t passed_tests;
    uint32_t failed_tests;
    uint32_t unexpected_frames;

    uint32_t last_duration_ms;
} CanLoopbackDiagnosticSnapshot;

/**
 * @brief Initializes the CAN loopback diagnostic module.
 *
 * This function clears all runtime diagnostic state. It does not transmit
 * a CAN frame and does not read from the CAN receive FIFO.
 *
 * @return true when initialization completed successfully.
 */
bool CanLoopbackDiagnostic_Init(void);

/**
 * @brief Starts one non-blocking internal-loopback diagnostic.
 *
 * The function submits a known CAN frame through CanService and returns
 * immediately. Completion is detected later through
 * CanLoopbackDiagnostic_HandleFrame() or timeout processing.
 *
 * Only one loopback diagnostic may be active at a time.
 *
 * @return Detailed result of the start request.
 */
CanLoopbackStartResult CanLoopbackDiagnostic_Start(void);

/**
 * @brief Handles one CAN frame routed by CanDispatcher.
 *
 * This function does not read directly from the CAN receive FIFO.
 *
 * A frame is claimed only when its identifier belongs to the loopback
 * diagnostic. Matching payload and length are validated internally.
 *
 * @param frame Received CAN frame.
 *
 * @return true when the frame belongs to this diagnostic;
 *         otherwise false.
 */
bool CanLoopbackDiagnostic_HandleFrame(
    const CanFrame *frame
);

/**
 * @brief Processes the pending diagnostic timeout.
 *
 * This function is non-blocking and shall be called repeatedly from the
 * main application loop.
 */
void CanLoopbackDiagnostic_Process(void);

/**
 * @brief Reports whether a loopback diagnostic is currently pending.
 *
 * @return true when waiting for a looped-back frame; otherwise false.
 */
bool CanLoopbackDiagnostic_IsPending(void);

/**
 * @brief Copies the current loopback diagnostic state and counters.
 *
 * @param snapshot Destination for the diagnostic snapshot.
 *
 * @return true when the snapshot was copied;
 *         false when snapshot is NULL.
 */
bool CanLoopbackDiagnostic_GetSnapshot(
    CanLoopbackDiagnosticSnapshot *snapshot
);

/**
 * @brief Converts a loopback start result into diagnostic text.
 *
 * @param result Start result to convert.
 *
 * @return Constant null-terminated diagnostic string.
 */
const char *CanLoopbackDiagnostic_StartResultToString(
    CanLoopbackStartResult result
);

/**
 * @brief Converts a loopback completion result into diagnostic text.
 *
 * @param result Completion result to convert.
 *
 * @return Constant null-terminated diagnostic string.
 */
const char *CanLoopbackDiagnostic_ResultToString(
    CanLoopbackResult result
);

#endif /* CAN_LOOPBACK_DIAGNOSTIC_H */
