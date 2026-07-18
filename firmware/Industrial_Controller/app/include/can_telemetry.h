/**
 * @file can_telemetry.h
 * @brief Publishes bounded CAN status, analog, fault, and diagnostic telemetry.
 */

#ifndef CAN_TELEMETRY_H
#define CAN_TELEMETRY_H

#include <stdbool.h>
#include <stdint.h>

#include "can_service.h"

#define CAN_TELEMETRY_STATUS_PERIOD_MIN_MS       50U
#define CAN_TELEMETRY_STATUS_PERIOD_MAX_MS       1000U
#define CAN_TELEMETRY_ANALOG_PERIOD_MIN_MS       100U
#define CAN_TELEMETRY_ANALOG_PERIOD_MAX_MS       5000U
#define CAN_TELEMETRY_DIAGNOSTIC_PERIOD_MIN_MS   500U
#define CAN_TELEMETRY_DIAGNOSTIC_PERIOD_MAX_MS   10000U

/** @brief Immutable startup telemetry scheduling policy. */
typedef struct
{
    uint16_t status_period_ms;
    uint16_t analog_period_ms;
    uint16_t diagnostic_period_ms;
} CanTelemetryConfiguration;

/**
 * @brief Read-only telemetry scheduler, queue, and loopback diagnostics.
 */
typedef struct
{
    bool initialized;
    uint16_t status_period_ms;
    uint16_t analog_period_ms;
    uint16_t diagnostic_period_ms;

    uint32_t status_frames_sent;
    uint32_t status_frames_skipped;
    uint32_t analog_frames_sent;
    uint32_t analog_frames_skipped;
    uint32_t diagnostic_frames_sent;
    uint32_t diagnostic_frames_skipped;

    uint32_t fault_events_enqueued;
    uint32_t fault_events_sent;
    uint32_t fault_event_retries;
    uint32_t fault_events_dropped;

    uint32_t status_frames_received;
    uint32_t analog_frames_received;
    uint32_t fault_events_received;
    uint32_t diagnostic_frames_received;
    uint32_t malformed_frames_received;

    uint8_t fault_event_queue_depth;
    uint8_t status_rolling_counter;
    uint8_t analog_rolling_counter;
    uint8_t diagnostic_rolling_counter;
    uint8_t next_fault_event_sequence;

    CanFrame last_status_frame;
    CanFrame last_analog_frame;
    CanFrame last_fault_event_frame;
    CanFrame last_diagnostic_frame;
} CanTelemetryDiagnostics;

/**
 * @brief Initializes telemetry scheduling and event baselines.
 *
 * CanService and CanProtocol must already be ready. Initialization does not
 * transmit, acquire control, change state, clear faults, or modify outputs.
 *
 * @return true when telemetry initialized successfully.
 */
bool CanTelemetry_Init(void);

/** @brief Initializes telemetry with validated startup-only periods. */
bool CanTelemetry_InitWithConfiguration(
    const CanTelemetryConfiguration *configuration
);

/**
 * @brief Performs bounded event collection and at most one transmit attempt.
 */
void CanTelemetry_Process(void);

/**
 * @brief Observes a telemetry frame routed by CanDispatcher.
 *
 * This function never reads the CAN FIFO and never changes controller state.
 *
 * @param frame Received frame.
 * @return true when the standard identifier belongs to telemetry.
 */
bool CanTelemetry_HandleFrame(const CanFrame *frame);

/**
 * @brief Reports whether telemetry initialization succeeded.
 */
bool CanTelemetry_IsReady(void);

/**
 * @brief Copies the current telemetry diagnostic snapshot.
 */
bool CanTelemetry_GetDiagnostics(
    CanTelemetryDiagnostics *diagnostics
);

#endif /* CAN_TELEMETRY_H */
