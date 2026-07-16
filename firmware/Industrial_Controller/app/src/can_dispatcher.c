/**
 * @file can_dispatcher.c
 * @brief Implements single-owner CAN receive dispatching.
 */

#include "can_dispatcher.h"

#include "can_loopback_diagnostic.h"
#include "can_protocol.h"
#include "can_service.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * @brief Indicates whether the dispatcher initialized successfully.
 */
static bool dispatcher_ready = false;

/**
 * @brief Application-level CAN frame-routing counters.
 */
static CanDispatcherDiagnostics dispatcher_diagnostics;

/**
 * @brief Increments a diagnostic counter without allowing wraparound.
 *
 * Saturating counters preserve evidence that an event occurred instead of
 * silently returning to zero after an unsigned integer overflow.
 *
 * @param counter Counter to increment.
 */
static void CanDispatcher_IncrementCounter(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter < UINT32_MAX))
    {
        (*counter)++;
    }
}

bool CanDispatcher_Init(void)
{
    dispatcher_ready = false;

    memset(
        &dispatcher_diagnostics,
        0,
        sizeof(dispatcher_diagnostics)
    );

    /*
     * The dispatcher cannot own reception until the transport layer has
     * successfully configured and started the CAN peripheral.
     */
    if (!CanService_IsReady())
    {
        return false;
    }

    dispatcher_ready = true;

    return true;
}

void CanDispatcher_Process(void)
{
    CanFrame received_frame = {0};

    if (!dispatcher_ready)
    {
        return;
    }

    /*
     * This is the only application-level location that may remove a frame
     * from the CAN receive FIFO after the legacy CommandHandler ownership
     * has been migrated.
     *
     * CanService_TryReceive() is non-blocking, so this function returns
     * immediately when no complete frame is available.
     */
    if (!CanService_TryReceive(
            &received_frame))
    {
        return;
    }

    CanDispatcher_IncrementCounter(
        &dispatcher_diagnostics.received_frames
    );

    /*
     * Diagnostic traffic is checked first because it belongs to a dedicated
     * identifier and must not be interpreted as an application command.
     */
    if (CanLoopbackDiagnostic_HandleFrame(
            &received_frame))
    {
        CanDispatcher_IncrementCounter(
            &dispatcher_diagnostics.diagnostic_frames
        );

        return;
    }

    /*
     * CanProtocol_HandleFrame() returns true whenever the identifier belongs
     * to the application protocol, even if the protocol later rejects the
     * request because its contents are invalid.
     */
    if (CanProtocol_HandleFrame(
            &received_frame))
    {
        CanDispatcher_IncrementCounter(
            &dispatcher_diagnostics.protocol_frames
        );

        return;
    }

    /*
     * Frames not claimed by any registered handler are counted for
     * diagnostics and otherwise ignored. Reception shall never block or
     * modify controller state merely because an unknown frame was received.
     */
    CanDispatcher_IncrementCounter(
        &dispatcher_diagnostics.unhandled_frames
    );
}

bool CanDispatcher_IsReady(void)
{
    return dispatcher_ready;
}

bool CanDispatcher_GetDiagnostics(
    CanDispatcherDiagnostics *diagnostics
)
{
    if (diagnostics == NULL)
    {
        return false;
    }

    *diagnostics =
        dispatcher_diagnostics;

    return true;
}