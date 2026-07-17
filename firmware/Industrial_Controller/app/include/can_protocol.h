/**
 * @file can_protocol.h
 * @brief Provides application-level CAN command and telemetry processing.
 */

#ifndef CAN_PROTOCOL_H
#define CAN_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#include "analog_monitor.h"
#include "can_protocol_definition.h"
#include "can_service.h"
#include "fault_manager.h"
#include "system_state_machine.h"

/**
 * @brief Snapshot of application-level CAN protocol diagnostics.
 *
 * These counters describe frames assigned to the application protocol.
 * Raw transport and frame-routing statistics belong to CanService and
 * CanDispatcher respectively.
 */
typedef struct
{
    uint32_t received_requests;
    uint32_t accepted_requests;
    uint32_t rejected_requests;
    uint32_t duplicate_requests;
    uint32_t duplicate_conflicts;
    uint32_t response_transmit_failures;
    uint32_t communication_timeouts;
    uint32_t internal_errors;
} CanProtocolDiagnostics;

/**
 * @brief Initializes application-level CAN protocol state.
 *
 * CanService_Init() must have completed successfully before this function
 * is called.
 *
 * Initialization does not grant remote-control ownership, enter RUNNING
 * state, or modify the requested PWM duty cycle.
 *
 * @return true when the protocol initialized successfully; otherwise false.
 */
bool CanProtocol_Init(void);

/**
 * @brief Handles one frame routed to the application CAN protocol.
 *
 * This function does not read directly from the CAN receive FIFO.
 * CanDispatcher owns reception and supplies received frames through this
 * interface.
 *
 * A return value of true means the frame identifier belongs to this
 * protocol. The request may still be rejected because of invalid version,
 * length, opcode, state, ownership, or command parameters.
 *
 * @param frame Received CAN frame.
 *
 * @return true when the frame belongs to the application protocol;
 *         otherwise false.
 */
bool CanProtocol_HandleFrame(
    const CanFrame *frame
);

/**
 * @brief Processes protocol timers, lease supervision, and queued responses.
 *
 * This function is non-blocking and does not remove frames from the CAN
 * receive FIFO. It shall be called repeatedly from the main application
 * loop.
 */
void CanProtocol_Process(void);

/**
 * @brief Reports whether the CAN protocol initialized successfully.
 *
 * @return true when initialized and available; otherwise false.
 */
bool CanProtocol_IsReady(void);

/**
 * @brief Reports whether one or more command responses remain queued.
 *
 * Telemetry uses this signal to preserve ACK/NACK transmit priority.
 *
 * @return true when a queued response is pending.
 */
bool CanProtocol_HasPendingResponses(void);

/**
 * @brief Encodes an internal controller state as a stable wire value.
 */
uint8_t CanProtocol_EncodeSystemState(SystemState state);

/**
 * @brief Encodes an internal fault identifier as a stable wire value.
 */
uint8_t CanProtocol_EncodeFault(FaultId fault);

/**
 * @brief Encodes an analog snapshot range as a stable wire value.
 */
uint8_t CanProtocol_EncodeAnalogRange(
    const AnalogMonitorSnapshot *snapshot
);

/**
 * @brief Encodes analog validity and persistent-range quality flags.
 */
uint8_t CanProtocol_EncodeAnalogQuality(
    const AnalogMonitorSnapshot *snapshot
);

/**
 * @brief Builds the complete protocol status flag byte.
 */
uint8_t CanProtocol_GetStatusFlags(void);

/**
 * @brief Copies the current protocol diagnostic counters.
 *
 * @param diagnostics Destination for the diagnostic snapshot.
 *
 * @return true when the snapshot was copied; false when diagnostics is NULL.
 */
bool CanProtocol_GetDiagnostics(
    CanProtocolDiagnostics *diagnostics
);

#endif /* CAN_PROTOCOL_H */
