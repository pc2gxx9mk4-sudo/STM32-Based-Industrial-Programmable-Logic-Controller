/**
 * @file fault_history.h
 * @brief Defines deterministic RAM-based fault-event history storage.
 */

#ifndef FAULT_HISTORY_H
#define FAULT_HISTORY_H

#include "fault_manager.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Maximum number of records retained in RAM.
 */
#define FAULT_HISTORY_CAPACITY 16U

/**
 * @brief Types of events stored in the fault history.
 */
typedef enum
{
    FAULT_HISTORY_EVENT_ACTIVATED = 0,
    FAULT_HISTORY_EVENT_CLEARED
} FaultHistoryEventType;

/**
 * @brief One diagnostic fault-history record.
 */
typedef struct
{
    uint32_t sequence;
    uint32_t timestamp_ms;
    FaultId fault;
    FaultHistoryEventType event_type;
    SystemState state_after_event;
} FaultHistoryRecord;

/**
 * @brief Initializes the RAM-based fault-history storage.
 *
 * Existing records are removed and sequence numbering starts from
 * its initial value for the current MCU boot.
 */
void FaultHistory_Init(void);

/**
 * @brief Adds one accepted fault event to the history.
 *
 * The module automatically assigns the sequence number and timestamp.
 * When the buffer is full, the oldest record is overwritten.
 *
 * @param fault Fault associated with the event.
 * @param event_type Whether the fault was activated or cleared.
 * @param state_after_event System state after the accepted event.
 * @return true if the record was stored; otherwise false.
 */
bool FaultHistory_RecordEvent(
    FaultId fault,
    FaultHistoryEventType event_type,
    SystemState state_after_event
);

/**
 * @brief Returns the number of currently retained records.
 *
 * @return Number of valid records from zero to FAULT_HISTORY_CAPACITY.
 */
size_t FaultHistory_GetCount(void);

/**
 * @brief Retrieves a record in chronological order.
 *
 * Index zero represents the oldest retained record.
 *
 * @param index Chronological record index.
 * @param record Destination for the copied record.
 * @return true if the index and destination are valid; otherwise false.
 */
bool FaultHistory_GetRecord(
    size_t index,
    FaultHistoryRecord *record
);

/**
 * @brief Removes all currently retained history records.
 *
 * Sequence numbering will continue increasing during the current boot
 * so that newly created records do not reuse earlier sequence numbers.
 */
void FaultHistory_Clear(void);

/**
 * @brief Converts an event type into a diagnostic string.
 *
 * @param event_type Event type to convert.
 * @return Constant string describing the event type.
 */
const char *FaultHistory_EventTypeToString(
    FaultHistoryEventType event_type
);

#endif /* FAULT_HISTORY_H */
