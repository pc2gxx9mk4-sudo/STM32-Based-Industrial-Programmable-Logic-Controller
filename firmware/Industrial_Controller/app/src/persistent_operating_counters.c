/**
 * @file persistent_operating_counters.c
 * @brief Implements circular, CRC-protected persistent operating counters.
 */

#include "persistent_operating_counters.h"

#include "fram_device.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifndef PERSISTENT_OPERATING_COUNTERS_VALUE_MAX
#define PERSISTENT_OPERATING_COUNTERS_VALUE_MAX UINT32_MAX
#endif

#ifndef PERSISTENT_OPERATING_COUNTERS_TIME_VALUE_MAX
#define PERSISTENT_OPERATING_COUNTERS_TIME_VALUE_MAX UINT64_MAX
#endif

#ifndef PERSISTENT_OPERATING_COUNTERS_DIAGNOSTIC_MAX
#define PERSISTENT_OPERATING_COUNTERS_DIAGNOSTIC_MAX UINT32_MAX
#endif

#define POC_STORAGE_BASE_ADDRESS       0x0400U
#define POC_STORAGE_LENGTH             0x0400U
#define POC_RECORD_LENGTH              128U
#define POC_BODY_LENGTH                124U
#define POC_COMMIT_OFFSET              124U
#define POC_COMMIT_LENGTH              4U
#define POC_MAGIC                      0x544E4349UL
#define POC_MEDIA_VERSION              1U
#define POC_VALID_COMMIT               0xA75BC43DUL
#define POC_INVALID_COMMIT             0x00000000UL
#define POC_CRC_POLYNOMIAL             0xEDB88320UL
#define POC_SERIAL_HALF_RANGE          0x80000000UL
#define POC_RETRY_BACKOFF_MS           1000U

#define POC_MAGIC_OFFSET               0U
#define POC_MEDIA_VERSION_OFFSET       4U
#define POC_RECORD_LENGTH_OFFSET       6U
#define POC_GENERATION_OFFSET          8U
#define POC_BOOT_COUNT_OFFSET          12U
#define POC_RUN_TIME_OFFSET            16U
#define POC_RUN_ENTRY_OFFSET           24U
#define POC_RUN_EXIT_OFFSET            28U
#define POC_INTERRUPTED_RUN_OFFSET     32U
#define POC_RESET_UNKNOWN_OFFSET       36U
#define POC_RESET_POWER_OFFSET         40U
#define POC_RESET_PIN_OFFSET           44U
#define POC_RESET_SOFTWARE_OFFSET      48U
#define POC_RESET_WATCHDOG_OFFSET      52U
#define POC_RESET_MULTIPLE_OFFSET      56U
#define POC_LAST_RESET_CAUSE_OFFSET    60U
#define POC_RUNNING_OFFSET             61U
#define POC_RESERVED_OFFSET            62U
#define POC_RESERVED_LENGTH            58U
#define POC_CRC_OFFSET                 120U
#define POC_CRC_INPUT_LENGTH           120U

typedef struct
{
    uint32_t generation;
    uint32_t boot_count;
    uint64_t total_run_time_ms;
    uint32_t run_entry_count;
    uint32_t run_exit_count;
    uint32_t interrupted_run_count;
    uint32_t reset_cause_counts[
        PERSISTENT_OPERATING_COUNTERS_RESET_CAUSE_COUNT
    ];
    ResetCause last_reset_cause;
    bool running;
} PersistentOperatingCountersRecord;

static PersistentOperatingCountersSnapshot counter_snapshot;
static bool scan_slot_valid[PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT];
static uint8_t scan_records[
    PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT
][POC_RECORD_LENGTH];
static uint8_t active_record[POC_RECORD_LENGTH];
static uint8_t verify_record[POC_RECORD_LENGTH];
static SystemState last_observed_state;
static uint32_t last_observed_tick_ms;
static uint32_t last_checkpoint_tick_ms;
static uint32_t retry_not_before_ms;

_Static_assert(
    PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT * POC_RECORD_LENGTH ==
    POC_STORAGE_LENGTH,
    "Counter slots must exactly fill the assigned F-RAM range"
);

_Static_assert(
    POC_STORAGE_BASE_ADDRESS + POC_STORAGE_LENGTH == 0x0800U,
    "Counter storage must end before reset/storage health metadata"
);

_Static_assert(
    POC_COMMIT_OFFSET + POC_COMMIT_LENGTH == POC_RECORD_LENGTH,
    "Counter commit marker must end the record"
);

_Static_assert(
    POC_RESERVED_OFFSET + POC_RESERVED_LENGTH == POC_CRC_OFFSET,
    "Counter reserved bytes must end at the CRC"
);

_Static_assert(
    RESET_CAUSE_UNKNOWN == 0 &&
    RESET_CAUSE_POWER_ON_OR_BROWNOUT == 1 &&
    RESET_CAUSE_PIN == 2 &&
    RESET_CAUSE_SOFTWARE == 3 &&
    RESET_CAUSE_INDEPENDENT_WATCHDOG == 4 &&
    RESET_CAUSE_MULTIPLE == 5,
    "Reset-cause media codes require explicit enum values 0 through 5"
);

static void PersistentOperatingCounters_IncrementDiagnostic(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter <
         (uint32_t)PERSISTENT_OPERATING_COUNTERS_DIAGNOSTIC_MAX))
    {
        (*counter)++;
    }
}

static void PersistentOperatingCounters_IncrementValue(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter <
         (uint32_t)PERSISTENT_OPERATING_COUNTERS_VALUE_MAX))
    {
        (*counter)++;
    }
}

static void PersistentOperatingCounters_AddRunTime(uint32_t elapsed_ms)
{
    const uint64_t maximum =
        (uint64_t)PERSISTENT_OPERATING_COUNTERS_TIME_VALUE_MAX;

    if (counter_snapshot.total_run_time_ms >= maximum)
    {
        counter_snapshot.total_run_time_ms = maximum;
        return;
    }

    if ((uint64_t)elapsed_ms >
        (maximum - counter_snapshot.total_run_time_ms))
    {
        counter_snapshot.total_run_time_ms = maximum;
        return;
    }

    counter_snapshot.total_run_time_ms += (uint64_t)elapsed_ms;
}

static uint16_t PersistentOperatingCounters_DecodeU16(
    const uint8_t *bytes
)
{
    return (uint16_t)bytes[0] |
           ((uint16_t)bytes[1] << 8U);
}

static uint32_t PersistentOperatingCounters_DecodeU32(
    const uint8_t *bytes
)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static uint64_t PersistentOperatingCounters_DecodeU64(
    const uint8_t *bytes
)
{
    return (uint64_t)PersistentOperatingCounters_DecodeU32(bytes) |
           ((uint64_t)PersistentOperatingCounters_DecodeU32(
                &bytes[4]) << 32U);
}

static void PersistentOperatingCounters_EncodeU16(
    uint8_t *bytes,
    uint16_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)(value >> 8U);
}

static void PersistentOperatingCounters_EncodeU32(
    uint8_t *bytes,
    uint32_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)(value >> 24U);
}

static void PersistentOperatingCounters_EncodeU64(
    uint8_t *bytes,
    uint64_t value
)
{
    PersistentOperatingCounters_EncodeU32(
        bytes,
        (uint32_t)(value & UINT32_MAX)
    );
    PersistentOperatingCounters_EncodeU32(
        &bytes[4],
        (uint32_t)(value >> 32U)
    );
}

static uint32_t PersistentOperatingCounters_CalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    uint32_t crc = 0xFFFFFFFFUL;

    for (size_t index = 0U; index < length; index++)
    {
        crc ^= (uint32_t)data[index];

        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc = (crc >> 1U) ^ POC_CRC_POLYNOMIAL;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }

    return crc ^ 0xFFFFFFFFUL;
}

static uint16_t PersistentOperatingCounters_SlotAddress(
    uint8_t slot_index
)
{
    return (uint16_t)(
        POC_STORAGE_BASE_ADDRESS +
        ((uint16_t)slot_index * POC_RECORD_LENGTH)
    );
}

static bool PersistentOperatingCounters_DecodeRecord(
    const uint8_t *encoded,
    PersistentOperatingCountersRecord *record
)
{
    if ((PersistentOperatingCounters_DecodeU32(
             &encoded[POC_MAGIC_OFFSET]) != POC_MAGIC) ||
        (PersistentOperatingCounters_DecodeU16(
             &encoded[POC_MEDIA_VERSION_OFFSET]) !=
         POC_MEDIA_VERSION) ||
        (PersistentOperatingCounters_DecodeU16(
             &encoded[POC_RECORD_LENGTH_OFFSET]) !=
         POC_RECORD_LENGTH) ||
        (encoded[POC_LAST_RESET_CAUSE_OFFSET] >
         (uint8_t)RESET_CAUSE_MULTIPLE) ||
        (encoded[POC_RUNNING_OFFSET] > 1U))
    {
        PersistentOperatingCounters_IncrementDiagnostic(
            &counter_snapshot.scan_format_failures
        );
        return false;
    }

    for (size_t index = 0U; index < POC_RESERVED_LENGTH; index++)
    {
        if (encoded[POC_RESERVED_OFFSET + index] != 0U)
        {
            PersistentOperatingCounters_IncrementDiagnostic(
                &counter_snapshot.scan_format_failures
            );
            return false;
        }
    }

    const uint32_t expected_crc =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_CRC_OFFSET]
        );
    const uint32_t actual_crc =
        PersistentOperatingCounters_CalculateCrc32(
            encoded,
            POC_CRC_INPUT_LENGTH
        );

    if (expected_crc != actual_crc)
    {
        PersistentOperatingCounters_IncrementDiagnostic(
            &counter_snapshot.scan_crc_failures
        );
        return false;
    }

    memset(record, 0, sizeof(*record));
    record->generation =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_GENERATION_OFFSET]
        );
    record->boot_count =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_BOOT_COUNT_OFFSET]
        );
    record->total_run_time_ms =
        PersistentOperatingCounters_DecodeU64(
            &encoded[POC_RUN_TIME_OFFSET]
        );
    record->run_entry_count =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RUN_ENTRY_OFFSET]
        );
    record->run_exit_count =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RUN_EXIT_OFFSET]
        );
    record->interrupted_run_count =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_INTERRUPTED_RUN_OFFSET]
        );
    record->reset_cause_counts[RESET_CAUSE_UNKNOWN] =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RESET_UNKNOWN_OFFSET]
        );
    record->reset_cause_counts[RESET_CAUSE_POWER_ON_OR_BROWNOUT] =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RESET_POWER_OFFSET]
        );
    record->reset_cause_counts[RESET_CAUSE_PIN] =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RESET_PIN_OFFSET]
        );
    record->reset_cause_counts[RESET_CAUSE_SOFTWARE] =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RESET_SOFTWARE_OFFSET]
        );
    record->reset_cause_counts[RESET_CAUSE_INDEPENDENT_WATCHDOG] =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RESET_WATCHDOG_OFFSET]
        );
    record->reset_cause_counts[RESET_CAUSE_MULTIPLE] =
        PersistentOperatingCounters_DecodeU32(
            &encoded[POC_RESET_MULTIPLE_OFFSET]
        );
    record->last_reset_cause =
        (ResetCause)encoded[POC_LAST_RESET_CAUSE_OFFSET];
    record->running = encoded[POC_RUNNING_OFFSET] != 0U;
    return true;
}

static void PersistentOperatingCounters_LoadRecord(
    const PersistentOperatingCountersRecord *record,
    uint8_t slot_index
)
{
    counter_snapshot.newest_record_valid = true;
    counter_snapshot.newest_record_running = record->running;
    counter_snapshot.newest_slot_index = slot_index;
    counter_snapshot.next_slot_index =
        (uint8_t)((slot_index + 1U) %
                  PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT);
    counter_snapshot.newest_generation = record->generation;
    counter_snapshot.next_generation = record->generation + 1U;
    counter_snapshot.boot_count = record->boot_count;
    counter_snapshot.total_run_time_ms = record->total_run_time_ms;
    counter_snapshot.run_entry_count = record->run_entry_count;
    counter_snapshot.run_exit_count = record->run_exit_count;
    counter_snapshot.interrupted_run_count =
        record->interrupted_run_count;
    memcpy(
        counter_snapshot.reset_cause_counts,
        record->reset_cause_counts,
        sizeof(counter_snapshot.reset_cause_counts)
    );
    counter_snapshot.last_reset_cause = record->last_reset_cause;
}

static bool PersistentOperatingCounters_SelectNewest(void)
{
    uint8_t selected_slot =
        PERSISTENT_OPERATING_COUNTERS_NO_SLOT;

    for (uint8_t left = 0U;
         left < PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT;
         left++)
    {
        if (!scan_slot_valid[left])
        {
            continue;
        }

        const uint32_t left_generation =
            PersistentOperatingCounters_DecodeU32(
                &scan_records[left][POC_GENERATION_OFFSET]
            );

        for (uint8_t right = (uint8_t)(left + 1U);
             right < PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT;
             right++)
        {
            if (!scan_slot_valid[right])
            {
                continue;
            }

            const uint32_t right_generation =
                PersistentOperatingCounters_DecodeU32(
                    &scan_records[right][POC_GENERATION_OFFSET]
                );
            const uint32_t difference =
                left_generation - right_generation;

            if (((difference == 0U) &&
                 (memcmp(
                      scan_records[left],
                      scan_records[right],
                      POC_RECORD_LENGTH) != 0)) ||
                (difference == POC_SERIAL_HALF_RANGE))
            {
                return false;
            }
        }
    }

    for (uint8_t candidate = 0U;
         candidate < PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT;
         candidate++)
    {
        if (!scan_slot_valid[candidate])
        {
            continue;
        }

        const uint32_t candidate_generation =
            PersistentOperatingCounters_DecodeU32(
                &scan_records[candidate][POC_GENERATION_OFFSET]
            );
        bool newest = true;

        for (uint8_t other = 0U;
             other < PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT;
             other++)
        {
            if ((other == candidate) || !scan_slot_valid[other])
            {
                continue;
            }

            const uint32_t other_generation =
                PersistentOperatingCounters_DecodeU32(
                    &scan_records[other][POC_GENERATION_OFFSET]
                );
            const uint32_t difference =
                candidate_generation - other_generation;

            if ((difference != 0U) &&
                (difference >= POC_SERIAL_HALF_RANGE))
            {
                newest = false;
                break;
            }
        }

        if (newest)
        {
            selected_slot = candidate;
            break;
        }
    }

    if (counter_snapshot.valid_record_count == 0U)
    {
        counter_snapshot.next_slot_index = 0U;
        counter_snapshot.next_generation = 1U;
        return true;
    }

    if (selected_slot == PERSISTENT_OPERATING_COUNTERS_NO_SLOT)
    {
        return false;
    }

    PersistentOperatingCountersRecord newest_record;

    if (!PersistentOperatingCounters_DecodeRecord(
            scan_records[selected_slot],
            &newest_record))
    {
        return false;
    }

    PersistentOperatingCounters_LoadRecord(
        &newest_record,
        selected_slot
    );
    return true;
}

static bool PersistentOperatingCounters_Scan(void)
{
    memset(scan_slot_valid, 0, sizeof(scan_slot_valid));
    memset(scan_records, 0, sizeof(scan_records));

    for (uint8_t slot = 0U;
         slot < PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT;
         slot++)
    {
        if (!FramDevice_Read(
                PersistentOperatingCounters_SlotAddress(slot),
                scan_records[slot],
                POC_RECORD_LENGTH))
        {
            PersistentOperatingCounters_IncrementDiagnostic(
                &counter_snapshot.recovery_io_failures
            );
            return false;
        }

        PersistentOperatingCounters_IncrementDiagnostic(
            &counter_snapshot.scan_reads
        );

        if (PersistentOperatingCounters_DecodeU32(
                &scan_records[slot][POC_COMMIT_OFFSET]) !=
            POC_VALID_COMMIT)
        {
            PersistentOperatingCounters_IncrementDiagnostic(
                &counter_snapshot.scanned_uncommitted_records
            );
            continue;
        }

        PersistentOperatingCountersRecord decoded;

        if (!PersistentOperatingCounters_DecodeRecord(
                scan_records[slot],
                &decoded))
        {
            continue;
        }

        scan_slot_valid[slot] = true;
        counter_snapshot.valid_record_count++;
        PersistentOperatingCounters_IncrementDiagnostic(
            &counter_snapshot.scanned_valid_records
        );
    }

    if (!PersistentOperatingCounters_SelectNewest())
    {
        counter_snapshot.recovery_conflict = true;
        return false;
    }

    return true;
}

static ResetCause PersistentOperatingCounters_NormalizeResetCause(
    ResetCause reset_cause
)
{
    if (reset_cause > RESET_CAUSE_MULTIPLE)
    {
        return RESET_CAUSE_UNKNOWN;
    }

    return reset_cause;
}

static void PersistentOperatingCounters_RequestCheckpoint(void)
{
    PersistentOperatingCounters_IncrementDiagnostic(
        &counter_snapshot.checkpoint_requests
    );

    if (counter_snapshot.checkpoint_pending ||
        counter_snapshot.write_active)
    {
        PersistentOperatingCounters_IncrementDiagnostic(
            &counter_snapshot.coalesced_checkpoint_requests
        );
    }

    counter_snapshot.checkpoint_pending = true;
}

static void PersistentOperatingCounters_SerializeActive(void)
{
    memset(active_record, 0, sizeof(active_record));
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_MAGIC_OFFSET],
        POC_MAGIC
    );
    PersistentOperatingCounters_EncodeU16(
        &active_record[POC_MEDIA_VERSION_OFFSET],
        POC_MEDIA_VERSION
    );
    PersistentOperatingCounters_EncodeU16(
        &active_record[POC_RECORD_LENGTH_OFFSET],
        POC_RECORD_LENGTH
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_GENERATION_OFFSET],
        counter_snapshot.next_generation
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_BOOT_COUNT_OFFSET],
        counter_snapshot.boot_count
    );
    PersistentOperatingCounters_EncodeU64(
        &active_record[POC_RUN_TIME_OFFSET],
        counter_snapshot.total_run_time_ms
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RUN_ENTRY_OFFSET],
        counter_snapshot.run_entry_count
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RUN_EXIT_OFFSET],
        counter_snapshot.run_exit_count
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_INTERRUPTED_RUN_OFFSET],
        counter_snapshot.interrupted_run_count
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RESET_UNKNOWN_OFFSET],
        counter_snapshot.reset_cause_counts[RESET_CAUSE_UNKNOWN]
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RESET_POWER_OFFSET],
        counter_snapshot.reset_cause_counts[
            RESET_CAUSE_POWER_ON_OR_BROWNOUT]
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RESET_PIN_OFFSET],
        counter_snapshot.reset_cause_counts[RESET_CAUSE_PIN]
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RESET_SOFTWARE_OFFSET],
        counter_snapshot.reset_cause_counts[RESET_CAUSE_SOFTWARE]
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RESET_WATCHDOG_OFFSET],
        counter_snapshot.reset_cause_counts[
            RESET_CAUSE_INDEPENDENT_WATCHDOG]
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_RESET_MULTIPLE_OFFSET],
        counter_snapshot.reset_cause_counts[RESET_CAUSE_MULTIPLE]
    );
    active_record[POC_LAST_RESET_CAUSE_OFFSET] =
        (uint8_t)counter_snapshot.last_reset_cause;
    active_record[POC_RUNNING_OFFSET] =
        counter_snapshot.running ? 1U : 0U;
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_CRC_OFFSET],
        PersistentOperatingCounters_CalculateCrc32(
            active_record,
            POC_CRC_INPUT_LENGTH)
    );
    PersistentOperatingCounters_EncodeU32(
        &active_record[POC_COMMIT_OFFSET],
        POC_VALID_COMMIT
    );
}

static void PersistentOperatingCounters_ResetActive(void)
{
    counter_snapshot.write_active = false;
    counter_snapshot.active_slot_index =
        PERSISTENT_OPERATING_COUNTERS_NO_SLOT;
    counter_snapshot.phase =
        PERSISTENT_OPERATING_COUNTERS_PHASE_IDLE;
    memset(active_record, 0, sizeof(active_record));
}

static void PersistentOperatingCounters_StartWrite(void)
{
    PersistentOperatingCounters_SerializeActive();
    counter_snapshot.active_slot_index =
        counter_snapshot.next_slot_index;
    counter_snapshot.checkpoint_pending = false;
    counter_snapshot.write_active = true;
    counter_snapshot.phase =
        PERSISTENT_OPERATING_COUNTERS_PHASE_INVALIDATE;
    PersistentOperatingCounters_IncrementDiagnostic(
        &counter_snapshot.write_attempts
    );
}

static void PersistentOperatingCounters_FinishFailure(
    bool verification_failure,
    uint32_t now_ms
)
{
    PersistentOperatingCounters_IncrementDiagnostic(
        &counter_snapshot.failed_writes
    );

    if (verification_failure)
    {
        PersistentOperatingCounters_IncrementDiagnostic(
            &counter_snapshot.verification_failures
        );
    }
    else
    {
        PersistentOperatingCounters_IncrementDiagnostic(
            &counter_snapshot.write_io_failures
        );
    }

    if (counter_snapshot.consecutive_write_failures < UINT8_MAX)
    {
        counter_snapshot.consecutive_write_failures++;
    }

    counter_snapshot.checkpoint_pending = true;
    PersistentOperatingCounters_ResetActive();

    if (counter_snapshot.consecutive_write_failures >=
        PERSISTENT_OPERATING_COUNTERS_MAX_WRITE_FAILURES)
    {
        counter_snapshot.writes_disabled = true;
        counter_snapshot.retry_waiting = false;
        return;
    }

    retry_not_before_ms = now_ms + POC_RETRY_BACKOFF_MS;
    counter_snapshot.retry_waiting = true;
    PersistentOperatingCounters_IncrementDiagnostic(
        &counter_snapshot.retry_count
    );
}

static void PersistentOperatingCounters_FinishSuccess(void)
{
    const uint8_t committed_slot =
        counter_snapshot.active_slot_index;

    if (!scan_slot_valid[committed_slot])
    {
        scan_slot_valid[committed_slot] = true;

        if (counter_snapshot.valid_record_count <
            PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT)
        {
            counter_snapshot.valid_record_count++;
        }
    }

    counter_snapshot.newest_record_valid = true;
    counter_snapshot.newest_record_running =
        active_record[POC_RUNNING_OFFSET] != 0U;
    counter_snapshot.newest_slot_index = committed_slot;
    counter_snapshot.newest_generation =
        PersistentOperatingCounters_DecodeU32(
            &active_record[POC_GENERATION_OFFSET]
        );
    counter_snapshot.next_slot_index =
        (uint8_t)((committed_slot + 1U) %
                  PERSISTENT_OPERATING_COUNTERS_SLOT_COUNT);
    counter_snapshot.next_generation =
        counter_snapshot.newest_generation + 1U;
    counter_snapshot.consecutive_write_failures = 0U;
    counter_snapshot.retry_waiting = false;
    PersistentOperatingCounters_IncrementDiagnostic(
        &counter_snapshot.successful_writes
    );
    PersistentOperatingCounters_ResetActive();
}

static bool PersistentOperatingCounters_RetryDue(uint32_t now_ms)
{
    if (!counter_snapshot.retry_waiting)
    {
        return true;
    }

    return (uint32_t)(now_ms - retry_not_before_ms) <
           POC_SERIAL_HALF_RANGE;
}

bool PersistentOperatingCounters_Init(
    ResetCause reset_cause,
    SystemState initial_state,
    uint32_t now_ms
)
{
    memset(&counter_snapshot, 0, sizeof(counter_snapshot));
    memset(scan_slot_valid, 0, sizeof(scan_slot_valid));
    memset(scan_records, 0, sizeof(scan_records));
    memset(active_record, 0, sizeof(active_record));
    memset(verify_record, 0, sizeof(verify_record));
    counter_snapshot.initialized = true;
    counter_snapshot.newest_slot_index =
        PERSISTENT_OPERATING_COUNTERS_NO_SLOT;
    counter_snapshot.active_slot_index =
        PERSISTENT_OPERATING_COUNTERS_NO_SLOT;
    counter_snapshot.next_slot_index = 0U;
    counter_snapshot.next_generation = 1U;
    counter_snapshot.phase =
        PERSISTENT_OPERATING_COUNTERS_PHASE_IDLE;
    last_observed_state = initial_state;
    last_observed_tick_ms = now_ms;
    last_checkpoint_tick_ms = now_ms;
    retry_not_before_ms = 0U;

    FramDeviceSnapshot device_snapshot;

    if (FramDevice_GetSnapshot(&device_snapshot) &&
        device_snapshot.ready &&
        PersistentOperatingCounters_Scan())
    {
        counter_snapshot.ready = true;
    }
    else
    {
        counter_snapshot.writes_disabled = true;
    }

    if (counter_snapshot.newest_record_running)
    {
        PersistentOperatingCounters_IncrementValue(
            &counter_snapshot.interrupted_run_count
        );
    }

    const ResetCause normalized_cause =
        PersistentOperatingCounters_NormalizeResetCause(reset_cause);
    counter_snapshot.last_reset_cause = normalized_cause;
    PersistentOperatingCounters_IncrementValue(
        &counter_snapshot.boot_count
    );
    PersistentOperatingCounters_IncrementValue(
        &counter_snapshot.reset_cause_counts[normalized_cause]
    );

    counter_snapshot.running = initial_state == SYSTEM_STATE_RUNNING;

    if (counter_snapshot.running)
    {
        PersistentOperatingCounters_IncrementValue(
            &counter_snapshot.run_entry_count
        );
    }

    PersistentOperatingCounters_RequestCheckpoint();
    return counter_snapshot.ready;
}

void PersistentOperatingCounters_Observe(
    SystemState current_state,
    uint32_t now_ms
)
{
    if (!counter_snapshot.initialized)
    {
        return;
    }

    const uint32_t elapsed_ms = now_ms - last_observed_tick_ms;

    if (last_observed_state == SYSTEM_STATE_RUNNING)
    {
        PersistentOperatingCounters_AddRunTime(elapsed_ms);
    }

    if ((last_observed_state != SYSTEM_STATE_RUNNING) &&
        (current_state == SYSTEM_STATE_RUNNING))
    {
        counter_snapshot.running = true;
        last_checkpoint_tick_ms = now_ms;
        PersistentOperatingCounters_IncrementValue(
            &counter_snapshot.run_entry_count
        );
        PersistentOperatingCounters_RequestCheckpoint();
    }
    else if ((last_observed_state == SYSTEM_STATE_RUNNING) &&
             (current_state != SYSTEM_STATE_RUNNING))
    {
        counter_snapshot.running = false;
        PersistentOperatingCounters_IncrementValue(
            &counter_snapshot.run_exit_count
        );
        PersistentOperatingCounters_RequestCheckpoint();
    }
    else if ((current_state == SYSTEM_STATE_RUNNING) &&
             ((uint32_t)(now_ms - last_checkpoint_tick_ms) >=
              PERSISTENT_OPERATING_COUNTERS_CHECKPOINT_INTERVAL_MS))
    {
        last_checkpoint_tick_ms = now_ms;
        PersistentOperatingCounters_RequestCheckpoint();
    }

    last_observed_state = current_state;
    last_observed_tick_ms = now_ms;
}

void PersistentOperatingCounters_Process(uint32_t now_ms)
{
    if (!counter_snapshot.initialized ||
        !counter_snapshot.ready ||
        counter_snapshot.writes_disabled)
    {
        return;
    }

    if (counter_snapshot.phase ==
        PERSISTENT_OPERATING_COUNTERS_PHASE_IDLE)
    {
        if (counter_snapshot.checkpoint_pending &&
            PersistentOperatingCounters_RetryDue(now_ms))
        {
            counter_snapshot.retry_waiting = false;
            PersistentOperatingCounters_StartWrite();
        }

        return;
    }

    const uint16_t slot_address =
        PersistentOperatingCounters_SlotAddress(
            counter_snapshot.active_slot_index
        );

    switch (counter_snapshot.phase)
    {
        case PERSISTENT_OPERATING_COUNTERS_PHASE_INVALIDATE:
        {
            const uint8_t invalid_marker[POC_COMMIT_LENGTH] = {0U};

            if (!FramDevice_Write(
                    (uint16_t)(slot_address + POC_COMMIT_OFFSET),
                    invalid_marker,
                    sizeof(invalid_marker)))
            {
                PersistentOperatingCounters_FinishFailure(false, now_ms);
                return;
            }

            if (scan_slot_valid[counter_snapshot.active_slot_index])
            {
                scan_slot_valid[counter_snapshot.active_slot_index] = false;

                if (counter_snapshot.valid_record_count > 0U)
                {
                    counter_snapshot.valid_record_count--;
                }
            }

            counter_snapshot.phase =
                PERSISTENT_OPERATING_COUNTERS_PHASE_WRITE_BODY;
            return;
        }

        case PERSISTENT_OPERATING_COUNTERS_PHASE_WRITE_BODY:
            if (!FramDevice_Write(
                    slot_address,
                    active_record,
                    POC_BODY_LENGTH))
            {
                PersistentOperatingCounters_FinishFailure(false, now_ms);
                return;
            }

            counter_snapshot.phase =
                PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_BODY;
            return;

        case PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_BODY:
            if (!FramDevice_Read(
                    slot_address,
                    verify_record,
                    sizeof(verify_record)))
            {
                PersistentOperatingCounters_FinishFailure(false, now_ms);
                return;
            }

            if ((memcmp(
                     verify_record,
                     active_record,
                     POC_BODY_LENGTH) != 0) ||
                (PersistentOperatingCounters_DecodeU32(
                     &verify_record[POC_COMMIT_OFFSET]) !=
                 POC_INVALID_COMMIT))
            {
                PersistentOperatingCounters_FinishFailure(true, now_ms);
                return;
            }

            counter_snapshot.phase =
                PERSISTENT_OPERATING_COUNTERS_PHASE_COMMIT;
            return;

        case PERSISTENT_OPERATING_COUNTERS_PHASE_COMMIT:
            if (!FramDevice_Write(
                    (uint16_t)(slot_address + POC_COMMIT_OFFSET),
                    &active_record[POC_COMMIT_OFFSET],
                    POC_COMMIT_LENGTH))
            {
                PersistentOperatingCounters_FinishFailure(false, now_ms);
                return;
            }

            counter_snapshot.phase =
                PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_COMMIT;
            return;

        case PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_COMMIT:
            if (!FramDevice_Read(
                    slot_address,
                    verify_record,
                    sizeof(verify_record)))
            {
                PersistentOperatingCounters_FinishFailure(false, now_ms);
                return;
            }

            if (memcmp(
                    verify_record,
                    active_record,
                    sizeof(verify_record)) != 0)
            {
                PersistentOperatingCounters_FinishFailure(true, now_ms);
                return;
            }

            PersistentOperatingCounters_FinishSuccess();
            return;

        case PERSISTENT_OPERATING_COUNTERS_PHASE_IDLE:
        default:
            PersistentOperatingCounters_ResetActive();
            return;
    }
}

bool PersistentOperatingCounters_HasPendingWork(void)
{
    return counter_snapshot.initialized &&
           counter_snapshot.ready &&
           !counter_snapshot.writes_disabled &&
           (counter_snapshot.checkpoint_pending ||
            counter_snapshot.write_active);
}

bool PersistentOperatingCounters_GetSnapshot(
    PersistentOperatingCountersSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = counter_snapshot;
    return true;
}

const char *PersistentOperatingCounters_PhaseToString(
    PersistentOperatingCountersPhase phase
)
{
    switch (phase)
    {
        case PERSISTENT_OPERATING_COUNTERS_PHASE_IDLE:
            return "IDLE";

        case PERSISTENT_OPERATING_COUNTERS_PHASE_INVALIDATE:
            return "INVALIDATE";

        case PERSISTENT_OPERATING_COUNTERS_PHASE_WRITE_BODY:
            return "WRITE_BODY";

        case PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_BODY:
            return "VERIFY_BODY";

        case PERSISTENT_OPERATING_COUNTERS_PHASE_COMMIT:
            return "COMMIT";

        case PERSISTENT_OPERATING_COUNTERS_PHASE_VERIFY_COMMIT:
            return "VERIFY_COMMIT";

        default:
            return "UNKNOWN";
    }
}
