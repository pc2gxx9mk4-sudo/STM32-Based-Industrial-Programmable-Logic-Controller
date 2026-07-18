/**
 * @file persistent_fault_history.h
 * @brief Defines deferred, power-loss-tolerant fault-event persistence.
 */

#ifndef PERSISTENT_FAULT_HISTORY_H
#define PERSISTENT_FAULT_HISTORY_H

#include "fault_history.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Number of fixed records retained in the F-RAM journal. */
#define PERSISTENT_FAULT_HISTORY_SLOT_COUNT 896U

/** @brief Maximum fault records waiting for deferred persistence. */
#define PERSISTENT_FAULT_HISTORY_QUEUE_CAPACITY 16U

/** @brief Sentinel used when no append slot is active. */
#define PERSISTENT_FAULT_HISTORY_NO_SLOT UINT16_MAX

/** @brief Cooperative journal append phase. */
typedef enum
{
    PERSISTENT_FAULT_HISTORY_PHASE_IDLE = 0,
    PERSISTENT_FAULT_HISTORY_PHASE_INVALIDATE,
    PERSISTENT_FAULT_HISTORY_PHASE_WRITE_BODY,
    PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_BODY,
    PERSISTENT_FAULT_HISTORY_PHASE_COMMIT,
    PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_COMMIT
} PersistentFaultHistoryPhase;

/** @brief Decoded persistent fault-event record. */
typedef struct
{
    uint32_t sequence;
    uint32_t boot_session_id;
    uint32_t timestamp_ms;
    FaultId fault;
    FaultHistoryEventType event_type;
    SystemState state_after_event;
} PersistentFaultHistoryRecord;

/** @brief Cached persistent fault-journal state and diagnostics. */
typedef struct
{
    bool initialized;
    bool ready;
    bool recovery_conflict;
    bool append_active;
    bool newest_record_valid;
    PersistentFaultHistoryPhase phase;
    uint8_t queue_depth;
    uint16_t valid_record_count;
    uint16_t next_slot_index;
    uint16_t active_slot_index;
    uint32_t next_sequence;
    uint32_t boot_session_id;
    PersistentFaultHistoryRecord newest_record;
    uint32_t scan_chunks_read;
    uint32_t scanned_valid_records;
    uint32_t scanned_uncommitted_records;
    uint32_t scan_format_failures;
    uint32_t scan_semantic_failures;
    uint32_t scan_crc_failures;
    uint32_t recovery_io_failures;
    uint32_t queued_records;
    uint32_t backfilled_records;
    uint32_t queue_drop_count;
    uint32_t unsupported_record_count;
    uint32_t unavailable_queue_attempts;
    uint32_t append_attempts;
    uint32_t successful_appends;
    uint32_t failed_appends;
    uint32_t append_io_failures;
    uint32_t verification_failures;
} PersistentFaultHistorySnapshot;

/**
 * @brief Performs a read-only journal scan and queues current RAM history.
 *
 * @return true when media recovery is unambiguous and appends are ready;
 * otherwise false.
 */
bool PersistentFaultHistory_Init(void);

/**
 * @brief Queues one RAM fault record for deferred persistence.
 *
 * This function never accesses media.
 *
 * @param record Accepted RAM fault-history record.
 * @return true when copied into the persistence queue; otherwise false.
 */
bool PersistentFaultHistory_QueueRecord(
    const FaultHistoryRecord *record
);

/**
 * @brief Executes at most one bounded journal media operation.
 */
void PersistentFaultHistory_Process(void);

/**
 * @brief Reports whether the journal needs main-loop persistence service.
 *
 * @return true when a record is queued or an append is active; otherwise
 * false.
 */
bool PersistentFaultHistory_HasPendingWork(void);

/**
 * @brief Copies cached journal state and counters.
 *
 * @param snapshot Destination snapshot.
 * @return true for a non-null destination; otherwise false.
 */
bool PersistentFaultHistory_GetSnapshot(
    PersistentFaultHistorySnapshot *snapshot
);

/**
 * @brief Copies the cached newest persistent record.
 *
 * @param record Destination record.
 * @return true when a newest record is available; otherwise false.
 */
bool PersistentFaultHistory_GetNewestRecord(
    PersistentFaultHistoryRecord *record
);

/** @brief Converts an append phase to a diagnostic string. */
const char *PersistentFaultHistory_PhaseToString(
    PersistentFaultHistoryPhase phase
);

#endif /* PERSISTENT_FAULT_HISTORY_H */
