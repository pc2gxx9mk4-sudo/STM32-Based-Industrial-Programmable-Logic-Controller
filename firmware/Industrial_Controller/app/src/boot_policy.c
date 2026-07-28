/**
 * @file boot_policy.c
 * @brief Implements pure boot identity and lifecycle policy.
 */

#include "boot_policy.h"

#include <string.h>

static bool BootPolicy_DigestIsUniform(
    const uint8_t digest[BOOT_IMAGE_SHA256_LENGTH],
    uint8_t value
)
{
    uint8_t difference = 0U;

    for (size_t index = 0U;
         index < BOOT_IMAGE_SHA256_LENGTH;
         index++)
    {
        difference |= (uint8_t)(digest[index] ^ value);
    }

    return difference == 0U;
}

static bool BootPolicy_ImageIdentityIsZero(
    const BootImageIdentity *identity
)
{
    if (identity == NULL)
    {
        return false;
    }

    return (identity->product_id == 0U) &&
           (identity->release_counter == 0U) &&
           (identity->image_length == 0U) &&
           (identity->image_crc32 == 0U) &&
           BootPolicy_DigestIsUniform(identity->image_sha256, 0U);
}

bool BootPolicy_ImageIdentityIsValid(
    const BootImageIdentity *identity
)
{
    return (identity != NULL) &&
           (identity->product_id != 0U) &&
           (identity->release_counter != 0U) &&
           (identity->image_length >= BOOT_IMAGE_MIN_LENGTH_BYTES) &&
           (identity->image_length <= BOOT_IMAGE_MAX_LENGTH_BYTES) &&
           !BootPolicy_DigestIsUniform(identity->image_sha256, 0x00U) &&
           !BootPolicy_DigestIsUniform(identity->image_sha256, 0xFFU);
}

bool BootPolicy_ImageIdentityIsEqual(
    const BootImageIdentity *left,
    const BootImageIdentity *right
)
{
    return (left != NULL) && (right != NULL) &&
           (left->product_id == right->product_id) &&
           (left->release_counter == right->release_counter) &&
           (left->image_length == right->image_length) &&
           (left->image_crc32 == right->image_crc32) &&
           (memcmp(left->image_sha256,
                   right->image_sha256,
                   BOOT_IMAGE_SHA256_LENGTH) == 0);
}

static bool BootPolicy_CandidateIsValid(
    const BootMetadata *metadata
)
{
    return BootPolicy_ImageIdentityIsValid(
               &metadata->candidate_image) &&
           (metadata->candidate_image.product_id ==
            metadata->confirmed_image.product_id) &&
           (metadata->candidate_image.release_counter >
            metadata->confirmed_image.release_counter) &&
           ((metadata->candidate_slot == BOOT_CANDIDATE_SLOT_A) ||
            (metadata->candidate_slot == BOOT_CANDIDATE_SLOT_B));
}

static bool BootPolicy_CandidateIsAbsent(
    const BootMetadata *metadata
)
{
    return BootPolicy_ImageIdentityIsZero(
               &metadata->candidate_image) &&
           (metadata->candidate_slot == BOOT_CANDIDATE_SLOT_NONE) &&
           (metadata->candidate_generation == 0U);
}

bool BootPolicy_MetadataIsValid(const BootMetadata *metadata)
{
    if ((metadata == NULL) ||
        !BootPolicy_ImageIdentityIsValid(
            &metadata->confirmed_image) ||
        (metadata->trial_attempts >
         BOOT_POLICY_TRIAL_ATTEMPT_LIMIT))
    {
        return false;
    }

    switch (metadata->state)
    {
        case BOOT_METADATA_STATE_CONFIRMED:
            return (metadata->trial_attempts == 0U) &&
                   !metadata->recovery_available &&
                   (metadata->active_release_counter ==
                    metadata->confirmed_image.release_counter) &&
                   BootPolicy_CandidateIsAbsent(metadata);

        case BOOT_METADATA_STATE_INSTALL_PENDING:
            return (metadata->trial_attempts == 0U) &&
                   !metadata->recovery_available &&
                   (metadata->active_release_counter ==
                    metadata->confirmed_image.release_counter) &&
                   BootPolicy_CandidateIsValid(metadata);

        case BOOT_METADATA_STATE_INSTALLING:
            return (metadata->trial_attempts == 0U) &&
                   metadata->recovery_available &&
                   (metadata->active_release_counter ==
                    metadata->confirmed_image.release_counter) &&
                   BootPolicy_CandidateIsValid(metadata);

        case BOOT_METADATA_STATE_TRIAL:
            return metadata->recovery_available &&
                   (metadata->active_release_counter ==
                    metadata->candidate_image.release_counter) &&
                   BootPolicy_CandidateIsValid(metadata);

        case BOOT_METADATA_STATE_ROLLBACK_PENDING:
            return metadata->recovery_available &&
                   ((metadata->active_release_counter ==
                     metadata->confirmed_image.release_counter) ||
                    (metadata->active_release_counter ==
                     metadata->candidate_image.release_counter)) &&
                   BootPolicy_CandidateIsValid(metadata);

        case BOOT_METADATA_STATE_RECOVERY_REQUIRED:
            if ((metadata->active_release_counter !=
                 metadata->confirmed_image.release_counter) &&
                (!BootPolicy_CandidateIsValid(metadata) ||
                 (metadata->active_release_counter !=
                  metadata->candidate_image.release_counter)))
            {
                return false;
            }
            return BootPolicy_CandidateIsAbsent(metadata) ||
                   BootPolicy_CandidateIsValid(metadata);

        default:
            return false;
    }
}

static bool BootPolicy_MetadataIsEqual(
    const BootMetadata *left,
    const BootMetadata *right
)
{
    return (left != NULL) && (right != NULL) &&
           (left->state == right->state) &&
           (left->trial_attempts == right->trial_attempts) &&
           (left->recovery_available == right->recovery_available) &&
           (left->candidate_slot == right->candidate_slot) &&
           (left->active_release_counter ==
            right->active_release_counter) &&
           (left->candidate_generation ==
            right->candidate_generation) &&
           BootPolicy_ImageIdentityIsEqual(
               &left->confirmed_image,
               &right->confirmed_image) &&
           BootPolicy_ImageIdentityIsEqual(
               &left->candidate_image,
               &right->candidate_image);
}

BootPolicyResult BootPolicy_CreateFactoryConfirmed(
    const BootImageIdentity *current_image,
    BootMetadata *output
)
{
    BootMetadata next;

    if (output == NULL)
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_ImageIdentityIsValid(current_image))
    {
        return BOOT_POLICY_RESULT_INVALID_IDENTITY;
    }

    memset(&next, 0, sizeof(next));
    next.state = BOOT_METADATA_STATE_CONFIRMED;
    next.candidate_slot = BOOT_CANDIDATE_SLOT_NONE;
    next.active_release_counter = current_image->release_counter;
    next.confirmed_image = *current_image;
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

BootPolicyResult BootPolicy_RequestInstall(
    const BootMetadata *current,
    const BootImageIdentity *candidate,
    BootCandidateSlot slot,
    uint32_t staged_generation,
    BootMetadata *output
)
{
    BootMetadata next;

    if ((current == NULL) || (candidate == NULL) || (output == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }
    if (current->state != BOOT_METADATA_STATE_CONFIRMED)
    {
        return BOOT_POLICY_RESULT_INVALID_STATE;
    }
    if (!BootPolicy_ImageIdentityIsValid(candidate) ||
        ((slot != BOOT_CANDIDATE_SLOT_A) &&
         (slot != BOOT_CANDIDATE_SLOT_B)))
    {
        return BOOT_POLICY_RESULT_INVALID_IDENTITY;
    }
    if ((candidate->product_id != current->confirmed_image.product_id) ||
        (candidate->release_counter <=
         current->confirmed_image.release_counter))
    {
        return BOOT_POLICY_RESULT_ROLLBACK_REJECTED;
    }

    next = *current;
    next.state = BOOT_METADATA_STATE_INSTALL_PENDING;
    next.candidate_slot = slot;
    next.candidate_generation = staged_generation;
    next.candidate_image = *candidate;
    next.trial_attempts = 0U;
    next.recovery_available = false;
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

BootPolicyResult BootPolicy_RecordRecoveryVerified(
    const BootMetadata *current,
    BootMetadata *output
)
{
    BootMetadata next;

    if ((current == NULL) || (output == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }
    if (current->state != BOOT_METADATA_STATE_INSTALL_PENDING)
    {
        return BOOT_POLICY_RESULT_INVALID_STATE;
    }

    next = *current;
    next.state = BOOT_METADATA_STATE_INSTALLING;
    next.recovery_available = true;
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

BootPolicyResult BootPolicy_RecordInstallComplete(
    const BootMetadata *current,
    const BootImageIdentity *installed_image,
    BootMetadata *output
)
{
    BootMetadata next;

    if ((current == NULL) || (installed_image == NULL) ||
        (output == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }
    if (current->state != BOOT_METADATA_STATE_INSTALLING)
    {
        return BOOT_POLICY_RESULT_INVALID_STATE;
    }
    if (!BootPolicy_ImageIdentityIsEqual(
            installed_image,
            &current->candidate_image))
    {
        return BOOT_POLICY_RESULT_IDENTITY_MISMATCH;
    }

    next = *current;
    next.state = BOOT_METADATA_STATE_TRIAL;
    next.active_release_counter =
        current->candidate_image.release_counter;
    next.trial_attempts = 0U;
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

BootPolicyResult BootPolicy_PrepareTrialBoot(
    const BootMetadata *current,
    BootMetadata *output,
    BootPolicyAction *action
)
{
    BootMetadata next;

    if ((current == NULL) || (output == NULL) || (action == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }
    if (current->state != BOOT_METADATA_STATE_TRIAL)
    {
        return BOOT_POLICY_RESULT_INVALID_STATE;
    }

    next = *current;
    if (current->trial_attempts < BOOT_POLICY_TRIAL_ATTEMPT_LIMIT)
    {
        next.trial_attempts++;
        *output = next;
        *action = BOOT_POLICY_ACTION_BOOT_TRIAL;
    }
    else
    {
        next.state = BOOT_METADATA_STATE_ROLLBACK_PENDING;
        *output = next;
        *action = BOOT_POLICY_ACTION_RESTORE_CONFIRMED;
    }
    return BOOT_POLICY_RESULT_SUCCESS;
}

static void BootPolicy_ClearCandidate(BootMetadata *metadata)
{
    metadata->candidate_slot = BOOT_CANDIDATE_SLOT_NONE;
    metadata->candidate_generation = 0U;
    memset(&metadata->candidate_image,
           0,
           sizeof(metadata->candidate_image));
}

BootPolicyResult BootPolicy_ConfirmTrial(
    const BootMetadata *current,
    const BootImageIdentity *running_image,
    BootMetadata *output
)
{
    BootMetadata next;

    if ((current == NULL) || (running_image == NULL) ||
        (output == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }
    if (current->state != BOOT_METADATA_STATE_TRIAL)
    {
        return BOOT_POLICY_RESULT_INVALID_STATE;
    }
    if (!BootPolicy_ImageIdentityIsEqual(
            running_image,
            &current->candidate_image))
    {
        return BOOT_POLICY_RESULT_IDENTITY_MISMATCH;
    }

    next = *current;
    next.state = BOOT_METADATA_STATE_CONFIRMED;
    next.confirmed_image = current->candidate_image;
    next.active_release_counter =
        current->candidate_image.release_counter;
    next.trial_attempts = 0U;
    next.recovery_available = false;
    BootPolicy_ClearCandidate(&next);
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

BootPolicyResult BootPolicy_RequestRollback(
    const BootMetadata *current,
    BootMetadata *output
)
{
    BootMetadata next;

    if ((current == NULL) || (output == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }
    if ((current->state != BOOT_METADATA_STATE_INSTALLING) &&
        (current->state != BOOT_METADATA_STATE_TRIAL))
    {
        return BOOT_POLICY_RESULT_INVALID_STATE;
    }

    next = *current;
    next.state = BOOT_METADATA_STATE_ROLLBACK_PENDING;
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

BootPolicyResult BootPolicy_RecordRollbackComplete(
    const BootMetadata *current,
    const BootImageIdentity *restored_image,
    BootMetadata *output
)
{
    BootMetadata next;

    if ((current == NULL) || (restored_image == NULL) ||
        (output == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }
    if (current->state != BOOT_METADATA_STATE_ROLLBACK_PENDING)
    {
        return BOOT_POLICY_RESULT_INVALID_STATE;
    }
    if (!BootPolicy_ImageIdentityIsEqual(
            restored_image,
            &current->confirmed_image))
    {
        return BOOT_POLICY_RESULT_IDENTITY_MISMATCH;
    }

    next = *current;
    next.state = BOOT_METADATA_STATE_CONFIRMED;
    next.active_release_counter =
        current->confirmed_image.release_counter;
    next.trial_attempts = 0U;
    next.recovery_available = false;
    BootPolicy_ClearCandidate(&next);
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

BootPolicyResult BootPolicy_RequireRecovery(
    const BootMetadata *current,
    BootMetadata *output
)
{
    BootMetadata next;

    if ((current == NULL) || (output == NULL))
    {
        return BOOT_POLICY_RESULT_INVALID_ARGUMENT;
    }
    if (!BootPolicy_MetadataIsValid(current))
    {
        return BOOT_POLICY_RESULT_INVALID_METADATA;
    }

    next = *current;
    next.state = BOOT_METADATA_STATE_RECOVERY_REQUIRED;
    *output = next;
    return BOOT_POLICY_RESULT_SUCCESS;
}

bool BootPolicy_IsAllowedSuccessor(
    const BootMetadata *current,
    const BootMetadata *successor
)
{
    BootMetadata expected;

    if (!BootPolicy_MetadataIsValid(current) ||
        !BootPolicy_MetadataIsValid(successor))
    {
        return false;
    }
    if (BootPolicy_MetadataIsEqual(current, successor))
    {
        return true;
    }

    switch (current->state)
    {
        case BOOT_METADATA_STATE_CONFIRMED:
            if ((BootPolicy_RequestInstall(
                     current,
                     &successor->candidate_image,
                     successor->candidate_slot,
                     successor->candidate_generation,
                     &expected) == BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            break;

        case BOOT_METADATA_STATE_INSTALL_PENDING:
            if ((BootPolicy_RecordRecoveryVerified(
                     current,
                     &expected) == BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            break;

        case BOOT_METADATA_STATE_INSTALLING:
            if ((BootPolicy_RecordInstallComplete(
                     current,
                     &current->candidate_image,
                     &expected) == BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            if ((BootPolicy_RequestRollback(current, &expected) ==
                 BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            break;

        case BOOT_METADATA_STATE_TRIAL:
        {
            BootPolicyAction action;
            if ((BootPolicy_PrepareTrialBoot(
                     current,
                     &expected,
                     &action) == BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            if ((BootPolicy_ConfirmTrial(
                     current,
                     &current->candidate_image,
                     &expected) == BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            if ((BootPolicy_RequestRollback(current, &expected) ==
                 BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            break;
        }

        case BOOT_METADATA_STATE_ROLLBACK_PENDING:
            if ((BootPolicy_RecordRollbackComplete(
                     current,
                     &current->confirmed_image,
                     &expected) == BOOT_POLICY_RESULT_SUCCESS) &&
                BootPolicy_MetadataIsEqual(&expected, successor))
            {
                return true;
            }
            break;

        case BOOT_METADATA_STATE_RECOVERY_REQUIRED:
        default:
            break;
    }

    if ((current->state != BOOT_METADATA_STATE_RECOVERY_REQUIRED) &&
        (BootPolicy_RequireRecovery(current, &expected) ==
         BOOT_POLICY_RESULT_SUCCESS) &&
        BootPolicy_MetadataIsEqual(&expected, successor))
    {
        return true;
    }
    return false;
}

BootPolicyAction BootPolicy_SelectAction(
    const BootMetadata *metadata,
    const BootImageIdentity *installed_image
)
{
    if (!BootPolicy_MetadataIsValid(metadata))
    {
        return BOOT_POLICY_ACTION_ENTER_RECOVERY;
    }

    switch (metadata->state)
    {
        case BOOT_METADATA_STATE_CONFIRMED:
            return BootPolicy_ImageIdentityIsEqual(
                       installed_image,
                       &metadata->confirmed_image) ?
                BOOT_POLICY_ACTION_BOOT_CONFIRMED :
                BOOT_POLICY_ACTION_ENTER_RECOVERY;

        case BOOT_METADATA_STATE_INSTALL_PENDING:
            return BootPolicy_ImageIdentityIsEqual(
                       installed_image,
                       &metadata->confirmed_image) ?
                BOOT_POLICY_ACTION_INSTALL_CANDIDATE :
                BOOT_POLICY_ACTION_ENTER_RECOVERY;

        case BOOT_METADATA_STATE_INSTALLING:
            return BOOT_POLICY_ACTION_RESUME_INSTALL;

        case BOOT_METADATA_STATE_TRIAL:
            return BootPolicy_ImageIdentityIsEqual(
                       installed_image,
                       &metadata->candidate_image) ?
                BOOT_POLICY_ACTION_PREPARE_TRIAL :
                BOOT_POLICY_ACTION_ENTER_RECOVERY;

        case BOOT_METADATA_STATE_ROLLBACK_PENDING:
            return BOOT_POLICY_ACTION_RESTORE_CONFIRMED;

        case BOOT_METADATA_STATE_RECOVERY_REQUIRED:
        default:
            return BOOT_POLICY_ACTION_ENTER_RECOVERY;
    }
}

const char *BootPolicy_StateToString(BootMetadataState state)
{
    switch (state)
    {
        case BOOT_METADATA_STATE_CONFIRMED:
            return "CONFIRMED";
        case BOOT_METADATA_STATE_INSTALL_PENDING:
            return "INSTALL_PENDING";
        case BOOT_METADATA_STATE_INSTALLING:
            return "INSTALLING";
        case BOOT_METADATA_STATE_TRIAL:
            return "TRIAL";
        case BOOT_METADATA_STATE_ROLLBACK_PENDING:
            return "ROLLBACK_PENDING";
        case BOOT_METADATA_STATE_RECOVERY_REQUIRED:
            return "RECOVERY_REQUIRED";
        default:
            return "UNKNOWN";
    }
}

const char *BootPolicy_ActionToString(BootPolicyAction action)
{
    switch (action)
    {
        case BOOT_POLICY_ACTION_BOOT_CONFIRMED:
            return "BOOT_CONFIRMED";
        case BOOT_POLICY_ACTION_INSTALL_CANDIDATE:
            return "INSTALL_CANDIDATE";
        case BOOT_POLICY_ACTION_RESUME_INSTALL:
            return "RESUME_INSTALL";
        case BOOT_POLICY_ACTION_PREPARE_TRIAL:
            return "PREPARE_TRIAL";
        case BOOT_POLICY_ACTION_BOOT_TRIAL:
            return "BOOT_TRIAL";
        case BOOT_POLICY_ACTION_RESTORE_CONFIRMED:
            return "RESTORE_CONFIRMED";
        case BOOT_POLICY_ACTION_ENTER_RECOVERY:
        default:
            return "ENTER_RECOVERY";
    }
}

const char *BootPolicy_ResultToString(BootPolicyResult result)
{
    switch (result)
    {
        case BOOT_POLICY_RESULT_SUCCESS:
            return "SUCCESS";
        case BOOT_POLICY_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";
        case BOOT_POLICY_RESULT_INVALID_IDENTITY:
            return "INVALID_IDENTITY";
        case BOOT_POLICY_RESULT_INVALID_METADATA:
            return "INVALID_METADATA";
        case BOOT_POLICY_RESULT_INVALID_STATE:
            return "INVALID_STATE";
        case BOOT_POLICY_RESULT_ROLLBACK_REJECTED:
            return "ROLLBACK_REJECTED";
        case BOOT_POLICY_RESULT_IDENTITY_MISMATCH:
            return "IDENTITY_MISMATCH";
        default:
            return "UNKNOWN";
    }
}
