/**
 * @file persistent_storage_scheduler.h
 * @brief Defines main-loop arbitration between persistent storage owners.
 */

#ifndef PERSISTENT_STORAGE_SCHEDULER_H
#define PERSISTENT_STORAGE_SCHEDULER_H

#include "system_state_machine.h"

#include <stdint.h>

/**
 * @brief Observes counters and services at most one persistence owner.
 *
 * Priority is fault journal, staged-image work, an independent NOR operation,
 * then operating counters.
 *
 * @param current_state Current controller operating state.
 * @param now_ms Current monotonic millisecond tick.
 */
void PersistentStorageScheduler_Process(
    SystemState current_state,
    uint32_t now_ms
);

#endif /* PERSISTENT_STORAGE_SCHEDULER_H */
