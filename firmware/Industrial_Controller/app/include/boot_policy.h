/**
 * @file boot_policy.h
 * @brief Defines pure anti-rollback and boot-lifecycle transitions.
 */

#ifndef BOOT_POLICY_H
#define BOOT_POLICY_H

#include "boot_metadata.h"

#include <stdbool.h>

/** @brief Read-only executor action selected from durable metadata. */
typedef enum
{
    BOOT_POLICY_ACTION_ENTER_RECOVERY = 0,
    BOOT_POLICY_ACTION_BOOT_CONFIRMED,
    BOOT_POLICY_ACTION_INSTALL_CANDIDATE,
    BOOT_POLICY_ACTION_RESUME_INSTALL,
    BOOT_POLICY_ACTION_PREPARE_TRIAL,
    BOOT_POLICY_ACTION_BOOT_TRIAL,
    BOOT_POLICY_ACTION_RESTORE_CONFIRMED
} BootPolicyAction;

/** @brief Result of the most recent pure policy request. */
typedef enum
{
    BOOT_POLICY_RESULT_SUCCESS = 0,
    BOOT_POLICY_RESULT_INVALID_ARGUMENT,
    BOOT_POLICY_RESULT_INVALID_IDENTITY,
    BOOT_POLICY_RESULT_INVALID_METADATA,
    BOOT_POLICY_RESULT_INVALID_STATE,
    BOOT_POLICY_RESULT_ROLLBACK_REJECTED,
    BOOT_POLICY_RESULT_IDENTITY_MISMATCH
} BootPolicyResult;

/** @brief Validates one complete signed-image identity. */
bool BootPolicy_ImageIdentityIsValid(
    const BootImageIdentity *identity
);

/** @brief Compares every field of two image identities. */
bool BootPolicy_ImageIdentityIsEqual(
    const BootImageIdentity *left,
    const BootImageIdentity *right
);

/** @brief Validates all invariants of one media-independent record. */
bool BootPolicy_MetadataIsValid(const BootMetadata *metadata);

/** @brief Validates an exact durable successor without performing I/O. */
bool BootPolicy_IsAllowedSuccessor(
    const BootMetadata *current,
    const BootMetadata *successor
);

/** @brief Creates the first confirmed record after independent verification. */
BootPolicyResult BootPolicy_CreateFactoryConfirmed(
    const BootImageIdentity *current_image,
    BootMetadata *output
);

/** @brief Binds a strictly newer authenticated candidate. */
BootPolicyResult BootPolicy_RequestInstall(
    const BootMetadata *current,
    const BootImageIdentity *candidate,
    BootCandidateSlot slot,
    uint32_t staged_generation,
    BootMetadata *output
);

/** @brief Records verified preservation of the confirmed recovery image. */
BootPolicyResult BootPolicy_RecordRecoveryVerified(
    const BootMetadata *current,
    BootMetadata *output
);

/** @brief Records exact candidate programming and enters trial state. */
BootPolicyResult BootPolicy_RecordInstallComplete(
    const BootMetadata *current,
    const BootImageIdentity *installed_image,
    BootMetadata *output
);

/**
 * @brief Advances a trial attempt before a jump or requests rollback.
 *
 * @param current Current durable TRIAL metadata.
 * @param output Destination updated metadata.
 * @param action Destination BOOT_TRIAL or RESTORE_CONFIRMED action.
 */
BootPolicyResult BootPolicy_PrepareTrialBoot(
    const BootMetadata *current,
    BootMetadata *output,
    BootPolicyAction *action
);

/** @brief Promotes an exactly matching running trial to confirmed. */
BootPolicyResult BootPolicy_ConfirmTrial(
    const BootMetadata *current,
    const BootImageIdentity *running_image,
    BootMetadata *output
);

/** @brief Moves an installing or trial image to rollback pending. */
BootPolicyResult BootPolicy_RequestRollback(
    const BootMetadata *current,
    BootMetadata *output
);

/** @brief Records exact restoration of the prior confirmed image. */
BootPolicyResult BootPolicy_RecordRollbackComplete(
    const BootMetadata *current,
    const BootImageIdentity *restored_image,
    BootMetadata *output
);

/** @brief Forces any valid metadata into fail-closed recovery state. */
BootPolicyResult BootPolicy_RequireRecovery(
    const BootMetadata *current,
    BootMetadata *output
);

/** @brief Selects the next non-mutating executor action. */
BootPolicyAction BootPolicy_SelectAction(
    const BootMetadata *metadata,
    const BootImageIdentity *installed_image
);

/** @brief Converts a durable state to a stable English string. */
const char *BootPolicy_StateToString(BootMetadataState state);

/** @brief Converts a policy action to a stable English string. */
const char *BootPolicy_ActionToString(BootPolicyAction action);

/** @brief Converts a policy result to a stable English string. */
const char *BootPolicy_ResultToString(BootPolicyResult result);

#endif /* BOOT_POLICY_H */
