/**
 * @file fault_history.c
 * @brief Implements deterministic RAM-based fault-event history storage.
 */

#include "fault_history.h"

#include "persistent_fault_history.h"

#include "stm32f4xx_hal.h"

/*
 * records contains only statically allocated storage.
 * No dynamic allocation is used, keeping memory usage deterministic.
 */
static FaultHistoryRecord records[FAULT_HISTORY_CAPACITY];

/*
 * next_write_index identifies the slot used by the next event.
 * When the buffer is full, this slot is also the oldest record.
 */
static size_t next_write_index = 0U;
static size_t record_count = 0U;
static uint32_t next_sequence = 1U;

void FaultHistory_Init(void)
{
    next_write_index = 0U;
    record_count = 0U;
    next_sequence = 1U;
}

bool FaultHistory_RecordEvent(
    FaultId fault,
    FaultHistoryEventType event_type,
    SystemState state_after_event
)
{
    /*
     * FAULT_NONE does not represent a real fault event and should
     * therefore never appear in the diagnostic history.
     */
    if (fault == FAULT_NONE)
    {
        return false;
    }

    if ((event_type != FAULT_HISTORY_EVENT_ACTIVATED) &&
        (event_type != FAULT_HISTORY_EVENT_CLEARED))
    {
        return false;
    }

    FaultHistoryRecord *const record =
        &records[next_write_index];

    record->sequence = next_sequence;
    record->timestamp_ms = HAL_GetTick();
    record->fault = fault;
    record->event_type = event_type;
    record->state_after_event = state_after_event;

    next_sequence++;

    /*
     * Advance to the next slot. Modulo arithmetic wraps the index
     * back to zero after the final buffer entry.
     */
    next_write_index =
        (next_write_index + 1U) % FAULT_HISTORY_CAPACITY;

    if (record_count < FAULT_HISTORY_CAPACITY)
    {
        record_count++;
    }

    /*
     * Persistence is best-effort and deferred. A queue failure must never
     * change the accepted RAM record or fault-transition result.
     */
    (void)PersistentFaultHistory_QueueRecord(record);

    return true;
}

size_t FaultHistory_GetCount(void)
{
    return record_count;
}

bool FaultHistory_GetRecord(
    size_t index,
    FaultHistoryRecord *record
)
{
    if ((record == NULL) || (index >= record_count))
    {
        return false;
    }

    /*
     * The oldest retained record is located record_count positions
     * behind the next write position.
     */
    const size_t oldest_index =
        (next_write_index +
         FAULT_HISTORY_CAPACITY -
         record_count) %
        FAULT_HISTORY_CAPACITY;

    const size_t physical_index =
        (oldest_index + index) %
        FAULT_HISTORY_CAPACITY;

    *record = records[physical_index];
    return true;
}

void FaultHistory_Clear(void)
{
    /*
     * Existing data does not need to be erased physically because
     * record_count determines which entries are valid.
     *
     * next_sequence is intentionally preserved so sequence numbers
     * are not reused during the current boot.
     */
    next_write_index = 0U;
    record_count = 0U;
}

const char *FaultHistory_EventTypeToString(
    FaultHistoryEventType event_type
)
{
    switch (event_type)
    {
        case FAULT_HISTORY_EVENT_ACTIVATED:
            return "ACTIVATED";

        case FAULT_HISTORY_EVENT_CLEARED:
            return "CLEARED";

        default:
            return "UNKNOWN";
    }
}
