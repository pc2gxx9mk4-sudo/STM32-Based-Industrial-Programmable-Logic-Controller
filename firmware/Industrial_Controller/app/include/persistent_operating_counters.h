/**
 * @file persistent_operating_counters.h
 * @brief Defines power-loss-tolerant persistent operating counters.
 */

#ifndef PERSISTENT_OPERATING_COUNTERS_H
#define PERSISTENT_OPERATING_COUNTERS_H

#include "reset_diagnostics.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Number of circular counter records in the frozen F-RAM range. */
#define PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT 8U

/** @brief Number of reset-cause counters in media format version 1. */
#define PERSISTENT_OPERATING_COUNTERS_RESET_CAUSE_COUNT 6U

/** @brief Sentinel used when no record slot is selected. */
#define PERSISTENT_OPERATING_COUNTERS_NO_SLOT UINT8_MAX

/** @brief RUNNING checkpoint interval in milliseconds. */
#define PERSISTENT_OPERATING_COUNTERS_CHECKPOINT_INTERVAL_MS 10000U

/** @brief Maximum consecutive write failures before writes are disabled. */
#define PERSISTENT_OPERATING_COUNTERS_MAX_WRITE_FAILURES 3U

/** @brief Cooperative persistent-counter write phase. */
typedef enum
{
    PERSISTENT_OPERATING_COUNTERS_PHASE_IDLE = 0,
    PERSISTENT_OPERATING_COUNTERS_PHASE_INVALIDATE,
    PERSISTENT_OPERATING_COUNTERS_PHASE_WRITE_BODY,
    PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_BODY,
    PERSISTENT_OPERATING_COUNTERS_PHASE_COMMIT,
    PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_COMMIT
} PersistentOperatingCountersPhase;

/** @brief Cached persistent operating-counter state and diagnostics. */
typedef struct
{
    bool initialized;
    bool ready;
    bool recovery_conflict;
    bool newest_record_valid;
    bool running;
    bool newest_record_running;
    bool checkpoint_pending;
    bool write_active;
    bool retry_waiting;
    bool writes_disabled;
    PersistentOperatingCountersPhase phase;
    uint8_t valid_record_count;
    uint8_t newest_slot_index;
    uint8_t next_slot_index;
    uint8_t active_slot_index;
    uint8_t consecutive_write_failures;
    ResetCause last_reset_cause;
    uint32_t newest_generation;
    uint32_t next_generation;
    uint32_t boot_count;
    uint64_t total_run_time_ms;
    uint32_t run_entry_count;
    uint32_t run_exit_count;
    uint32_t interrupted_run_count;
    uint32_t reset_cause_counts[
        PERSISTENT_OPERATING_COUNTERS_RESET_CAUSE_COUNT
    ];
    uint32_t scan_reads;
    uint32_t scanned_valid_records;
    uint32_t scanned_uncommitted_records;
    uint32_t scan_format_failures;
    uint32_t scan_crc_failures;
    uint32_t recovery_io_failures;
    uint32_t checkpoint_requests;
    uint32_t coalesced_checkpoint_requests;
    uint32_t write_attempts;
    uint32_t successful_writes;
    uint32_t failed_writes;
    uint32_t write_io_failures;
    uint32_t verification_failures;
    uint32_t retry_count;
} PersistentOperatingCountersSnapshot;

/**
 * @brief Recovers counters without writing and applies the current boot.
 *
 * @param reset_cause Reset cause captured before RCC flags were cleared.
 * @param initial_state State observed during module initialization.
 * @param now_ms Current monotonic millisecond tick.
 * @return true when persistent recovery is ready for writes; otherwise false.
 */
bool PersistentOperatingCounters_Init(
    ResetCause reset_cause,
    SystemState initial_state,
    uint32_t now_ms
);

/**
 * @brief Observes operating state and accumulates counters in RAM only.
 *
 * @param current_state Current controller operating state.
 * @param now_ms Current monotonic millisecond tick.
 */
void PersistentOperatingCounters_Observe(
    SystemState current_state,
    uint32_t now_ms
);

/**
 * @brief Advances at most one bounded F-RAM operation.
 *
 * @param now_ms Current monotonic millisecond tick.
 */
void PersistentOperatingCounters_Process(uint32_t now_ms);

/**
 * @brief Reports whether counter persistence needs main-loop service.
 *
 * @return true when a checkpoint is pending or active; otherwise false.
 */
bool PersistentOperatingCounters_HasPendingWork(void);

/**
 * @brief Copies the cached counter state without accessing media.
 *
 * @param snapshot Destination snapshot.
 * @return true for a non-null destination; otherwise false.
 */
bool PersistentOperatingCounters_GetSnapshot(
    PersistentOperatingCountersSnapshot *snapshot
);

/** @brief Converts a cooperative write phase to a diagnostic string. */
const char *PersistentOperatingCounters_PhaseToString(
    PersistentOperatingCountersPhase phase
);

#endif /* PERSISTENT_OPERATING_COUNTERS_H */
