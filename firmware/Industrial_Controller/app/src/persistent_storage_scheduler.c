/**
 * @file persistent_storage_scheduler.c
 * @brief Arbitrates cooperative persistent storage processing.
 */

#include "persistent_storage_scheduler.h"

#include "persistent_fault_history.h"
#include "persistent_operating_counters.h"

void PersistentStorageScheduler_Process(
    SystemState current_state,
    uint32_t now_ms
)
{
    PersistentOperatingCounters_Observe(current_state, now_ms);

    if (PersistentFaultHistory_HasPendingWork())
    {
        PersistentFaultHistory_Process();
    }
    else if (PersistentOperatingCounters_HasPendingWork())
    {
        PersistentOperatingCounters_Process(now_ms);
    }
}
