/**
 * @file can_dispatcher.h
 * @brief Owns CAN receive-FIFO consumption and routes received frames.
 */

#ifndef CAN_DISPATCHER_H
#define CAN_DISPATCHER_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Snapshot of CAN frame-routing diagnostics.
 *
 * These counters describe application-level routing only.
 * Hardware errors, FIFO overruns, bus-off events, and transport failures
 * remain the responsibility of CanService.
 */
typedef struct
{
    uint32_t received_frames;
    uint32_t protocol_frames;
    uint32_t diagnostic_frames;
    uint32_t telemetry_frames;
    uint32_t update_frames;
    uint32_t unhandled_frames;
} CanDispatcherDiagnostics;

/**
 * @brief Initializes the CAN receive dispatcher.
 *
 * CanService_Init() must have completed successfully before this function
 * is called.
 *
 * Initialization does not read from the receive FIFO and does not modify
 * controller state.
 *
 * @return true when the dispatcher initialized successfully;
 *         otherwise false.
 */
bool CanDispatcher_Init(void);

/**
 * @brief Receives and routes at most one CAN frame.
 *
 * This function is the only application-level owner of
 * CanService_TryReceive().
 *
 * Processing is non-blocking. When no complete CAN frame is available,
 * the function returns immediately.
 *
 * The function shall be called repeatedly from the main application loop.
 */
void CanDispatcher_Process(void);

/**
 * @brief Reports whether the dispatcher initialized successfully.
 *
 * @return true when initialized and available; otherwise false.
 */
bool CanDispatcher_IsReady(void);

/**
 * @brief Copies the current dispatcher diagnostic counters.
 *
 * @param diagnostics Destination for the diagnostic snapshot.
 *
 * @return true when the snapshot was copied;
 *         false when diagnostics is NULL.
 */
bool CanDispatcher_GetDiagnostics(
    CanDispatcherDiagnostics *diagnostics
);

#endif /* CAN_DISPATCHER_H */
