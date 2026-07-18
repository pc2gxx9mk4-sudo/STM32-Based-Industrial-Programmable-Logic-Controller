/**
 * @file boot_metadata.h
 * @brief Defines persistent boot state independently of its media encoding.
 */

#ifndef BOOT_METADATA_H
#define BOOT_METADATA_H

#include "boot_image_identity.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Fixed number of permitted trial application jumps. */
#define BOOT_POLICY_TRIAL_ATTEMPT_LIMIT 3U

/** @brief Staged-image slot bound into an install request. */
typedef enum
{
    BOOT_CANDIDATE_SLOT_A = 0,
    BOOT_CANDIDATE_SLOT_B = 1,
    BOOT_CANDIDATE_SLOT_NONE = 0xFF
} BootCandidateSlot;

/** @brief Durable boot lifecycle state. */
typedef enum
{
    BOOT_METADATA_STATE_CONFIRMED = 1,
    BOOT_METADATA_STATE_INSTALL_PENDING,
    BOOT_METADATA_STATE_INSTALLING,
    BOOT_METADATA_STATE_TRIAL,
    BOOT_METADATA_STATE_ROLLBACK_PENDING,
    BOOT_METADATA_STATE_RECOVERY_REQUIRED
} BootMetadataState;

/** @brief Media-independent boot policy record. */
typedef struct
{
    BootMetadataState state;
    uint8_t trial_attempts;
    bool recovery_available;
    BootCandidateSlot candidate_slot;
    uint32_t active_release_counter;
    uint32_t candidate_generation;
    BootImageIdentity confirmed_image;
    BootImageIdentity candidate_image;
} BootMetadata;

#endif /* BOOT_METADATA_H */
