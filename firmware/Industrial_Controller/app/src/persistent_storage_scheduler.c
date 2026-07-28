/**
 * @file persistent_storage_scheduler.c
 * @brief Arbitrates cooperative persistent storage processing.
 */

#include "persistent_storage_scheduler.h"

#include "persistent_fault_history.h"
#include "persistent_operating_counters.h"
#include "nor_flash_device.h"
#include "staged_image_storage.h"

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
    else if (StagedImageStorage_HasPendingWork())
    {
        StagedImageStorage_Process(now_ms);
    }
    else if (NorFlashDevice_IsBusy())
    {
        NorFlashDevice_Process(now_ms);
    }
    else if (PersistentOperatingCounters_HasPendingWork())
    {
        PersistentOperatingCounters_Process(now_ms);
    }
}
