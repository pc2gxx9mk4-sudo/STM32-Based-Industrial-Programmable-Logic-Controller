/**
 * @file boot_policy_host_test.c
 * @brief Exercises pure anti-rollback and boot lifecycle transitions.
 */

#include "boot_policy.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t assertion_count;

#define HOST_EXPECT(condition)                                           \
    do                                                                   \
    {                                                                    \
        assertion_count++;                                               \
        if (!(condition))                                                \
        {                                                                \
            fprintf(stderr,                                              \
                    "Assertion failed at %s:%d: %s\n",                  \
                    __FILE__,                                            \
                    __LINE__,                                            \
                    #condition);                                         \
            return false;                                                \
        }                                                                \
    } while (0)

static BootImageIdentity HostIdentity(
    uint32_t product,
    uint32_t version,
    uint32_t length,
    uint8_t seed
)
{
    BootImageIdentity identity;
    memset(&identity, 0, sizeof(identity));
    identity.product_id = product;
    identity.release_counter = version;
    identity.image_length = length;
    identity.image_crc32 = 0x10203040UL ^ version ^ length;
    for (size_t index = 0U;
         index < BOOT_IMAGE_SHA256_LENGTH;
         index++)
    {
        identity.image_sha256[index] =
            (uint8_t)(seed + (uint8_t)index);
    }
    return identity;
}

static bool HostMetadataEqual(
    const BootMetadata *left,
    const BootMetadata *right
)
{
    return (left->state == right->state) &&
           (left->trial_attempts == right->trial_attempts) &&
           (left->recovery_available == right->recovery_available) &&
           (left->candidate_slot == right->candidate_slot) &&
           (left->active_release_counter ==
            right->active_release_counter) &&
           (left->candidate_generation == right->candidate_generation) &&
           BootPolicy_ImageIdentityIsEqual(
               &left->confirmed_image,
               &right->confirmed_image) &&
           (BootPolicy_ImageIdentityIsEqual(
                &left->candidate_image,
                &right->candidate_image) ||
            ((left->candidate_image.product_id == 0U) &&
             (right->candidate_image.product_id == 0U) &&
             (left->candidate_image.release_counter == 0U) &&
             (right->candidate_image.release_counter == 0U) &&
             (left->candidate_image.image_length == 0U) &&
             (right->candidate_image.image_length == 0U) &&
             (left->candidate_image.image_crc32 == 0U) &&
             (right->candidate_image.image_crc32 == 0U) &&
             (memcmp(left->candidate_image.image_sha256,
                     right->candidate_image.image_sha256,
                     BOOT_IMAGE_SHA256_LENGTH) == 0)));
}

static bool HostTestIdentityValidation(void)
{
    BootImageIdentity valid = HostIdentity(
        1U,
        1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES,
        0x20U
    );
    HOST_EXPECT(BootPolicy_ImageIdentityIsValid(&valid));

    BootImageIdentity maximum = HostIdentity(
        1U,
        UINT32_MAX,
        BOOT_IMAGE_MAX_LENGTH_BYTES,
        0x40U
    );
    HOST_EXPECT(BootPolicy_ImageIdentityIsValid(&maximum));
    HOST_EXPECT(BootPolicy_ImageIdentityIsEqual(&valid, &valid));
    HOST_EXPECT(!BootPolicy_ImageIdentityIsEqual(&valid, &maximum));
    HOST_EXPECT(!BootPolicy_ImageIdentityIsEqual(NULL, &valid));
    HOST_EXPECT(!BootPolicy_ImageIdentityIsValid(NULL));

    BootImageIdentity invalid = valid;
    invalid.product_id = 0U;
    HOST_EXPECT(!BootPolicy_ImageIdentityIsValid(&invalid));
    invalid = valid;
    invalid.release_counter = 0U;
    HOST_EXPECT(!BootPolicy_ImageIdentityIsValid(&invalid));
    invalid = valid;
    invalid.image_length = BOOT_IMAGE_MIN_LENGTH_BYTES - 1U;
    HOST_EXPECT(!BootPolicy_ImageIdentityIsValid(&invalid));
    invalid = valid;
    invalid.image_length = BOOT_IMAGE_MAX_LENGTH_BYTES + 1U;
    HOST_EXPECT(!BootPolicy_ImageIdentityIsValid(&invalid));
    invalid = valid;
    memset(invalid.image_sha256, 0, sizeof(invalid.image_sha256));
    HOST_EXPECT(!BootPolicy_ImageIdentityIsValid(&invalid));
    invalid = valid;
    memset(invalid.image_sha256, 0xFF, sizeof(invalid.image_sha256));
    HOST_EXPECT(!BootPolicy_ImageIdentityIsValid(&invalid));

    invalid = valid;
    invalid.image_crc32 = 0U;
    HOST_EXPECT(BootPolicy_ImageIdentityIsValid(&invalid));
    return true;
}

static bool HostTestFactoryAndInstallPolicy(void)
{
    const BootImageIdentity confirmed =
        HostIdentity(1U, 10U, 100000U, 0x10U);
    BootMetadata metadata;
    memset(&metadata, 0xA5, sizeof(metadata));
    HOST_EXPECT(
        BootPolicy_CreateFactoryConfirmed(&confirmed, &metadata) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(BootPolicy_MetadataIsValid(&metadata));
    HOST_EXPECT(metadata.state == BOOT_METADATA_STATE_CONFIRMED);
    HOST_EXPECT(metadata.active_release_counter == 10U);
    HOST_EXPECT(metadata.candidate_slot == BOOT_CANDIDATE_SLOT_NONE);
    HOST_EXPECT(!metadata.recovery_available);
    HOST_EXPECT(metadata.trial_attempts == 0U);
    HOST_EXPECT(
        BootPolicy_SelectAction(&metadata, &confirmed) ==
        BOOT_POLICY_ACTION_BOOT_CONFIRMED
    );

    const BootMetadata baseline = metadata;
    BootMetadata output;
    memset(&output, 0x5A, sizeof(output));
    const BootMetadata sentinel = output;
    BootImageIdentity candidate =
        HostIdentity(1U, 11U, 120000U, 0x60U);
    HOST_EXPECT(
        BootPolicy_RequestInstall(
            &metadata,
            &candidate,
            BOOT_CANDIDATE_SLOT_B,
            0U,
            &output) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(BootPolicy_MetadataIsValid(&output));
    HOST_EXPECT(output.state == BOOT_METADATA_STATE_INSTALL_PENDING);
    HOST_EXPECT(output.candidate_slot == BOOT_CANDIDATE_SLOT_B);
    HOST_EXPECT(output.candidate_generation == 0U);
    HOST_EXPECT(BootPolicy_ImageIdentityIsEqual(
        &output.confirmed_image,
        &confirmed));
    HOST_EXPECT(BootPolicy_ImageIdentityIsEqual(
        &output.candidate_image,
        &candidate));
    HOST_EXPECT(HostMetadataEqual(&metadata, &baseline));

    BootImageIdentity rejected = candidate;
    rejected.release_counter = confirmed.release_counter;
    output = sentinel;
    HOST_EXPECT(
        BootPolicy_RequestInstall(
            &metadata,
            &rejected,
            BOOT_CANDIDATE_SLOT_A,
            1U,
            &output) == BOOT_POLICY_RESULT_ROLLBACK_REJECTED
    );
    HOST_EXPECT(HostMetadataEqual(&output, &sentinel));
    rejected.release_counter--;
    HOST_EXPECT(
        BootPolicy_RequestInstall(
            &metadata,
            &rejected,
            BOOT_CANDIDATE_SLOT_A,
            1U,
            &output) == BOOT_POLICY_RESULT_ROLLBACK_REJECTED
    );
    rejected = candidate;
    rejected.product_id = 2U;
    HOST_EXPECT(
        BootPolicy_RequestInstall(
            &metadata,
            &rejected,
            BOOT_CANDIDATE_SLOT_A,
            1U,
            &output) == BOOT_POLICY_RESULT_ROLLBACK_REJECTED
    );
    HOST_EXPECT(
        BootPolicy_RequestInstall(
            &metadata,
            &candidate,
            BOOT_CANDIDATE_SLOT_NONE,
            1U,
            &output) == BOOT_POLICY_RESULT_INVALID_IDENTITY
    );
    return true;
}

static bool HostCreatePending(
    BootMetadata *pending,
    BootImageIdentity *confirmed,
    BootImageIdentity *candidate
)
{
    *confirmed = HostIdentity(1U, 5U, 160000U, 0x11U);
    *candidate = HostIdentity(1U, 6U, 170000U, 0x51U);
    BootMetadata factory;
    if (BootPolicy_CreateFactoryConfirmed(confirmed, &factory) !=
        BOOT_POLICY_RESULT_SUCCESS)
    {
        return false;
    }
    return BootPolicy_RequestInstall(
               &factory,
               candidate,
               BOOT_CANDIDATE_SLOT_A,
               UINT32_MAX,
               pending) == BOOT_POLICY_RESULT_SUCCESS;
}

static bool HostTestCompleteLifecycle(void)
{
    BootMetadata pending;
    BootImageIdentity confirmed;
    BootImageIdentity candidate;
    HOST_EXPECT(HostCreatePending(
        &pending,
        &confirmed,
        &candidate));
    HOST_EXPECT(
        BootPolicy_SelectAction(&pending, &confirmed) ==
        BOOT_POLICY_ACTION_INSTALL_CANDIDATE
    );

    BootMetadata installing;
    HOST_EXPECT(
        BootPolicy_RecordRecoveryVerified(&pending, &installing) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(installing.state == BOOT_METADATA_STATE_INSTALLING);
    HOST_EXPECT(installing.recovery_available);
    HOST_EXPECT(BootPolicy_MetadataIsValid(&installing));
    HOST_EXPECT(
        BootPolicy_SelectAction(&installing, NULL) ==
        BOOT_POLICY_ACTION_RESUME_INSTALL
    );

    BootMetadata trial;
    HOST_EXPECT(
        BootPolicy_RecordInstallComplete(
            &installing,
            &candidate,
            &trial) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(trial.state == BOOT_METADATA_STATE_TRIAL);
    HOST_EXPECT(trial.trial_attempts == 0U);
    HOST_EXPECT(trial.active_release_counter == candidate.release_counter);
    HOST_EXPECT(BootPolicy_MetadataIsValid(&trial));
    HOST_EXPECT(
        BootPolicy_SelectAction(&trial, &candidate) ==
        BOOT_POLICY_ACTION_PREPARE_TRIAL
    );

    for (uint8_t expected_attempt = 1U;
         expected_attempt <= BOOT_POLICY_TRIAL_ATTEMPT_LIMIT;
         expected_attempt++)
    {
        BootMetadata next;
        BootPolicyAction action = BOOT_POLICY_ACTION_ENTER_RECOVERY;
        HOST_EXPECT(
            BootPolicy_PrepareTrialBoot(
                &trial,
                &next,
                &action) == BOOT_POLICY_RESULT_SUCCESS
        );
        HOST_EXPECT(action == BOOT_POLICY_ACTION_BOOT_TRIAL);
        HOST_EXPECT(next.state == BOOT_METADATA_STATE_TRIAL);
        HOST_EXPECT(next.trial_attempts == expected_attempt);
        HOST_EXPECT(BootPolicy_MetadataIsValid(&next));
        trial = next;
    }

    BootMetadata rollback;
    BootPolicyAction exhausted_action = BOOT_POLICY_ACTION_BOOT_TRIAL;
    HOST_EXPECT(
        BootPolicy_PrepareTrialBoot(
            &trial,
            &rollback,
            &exhausted_action) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(exhausted_action == BOOT_POLICY_ACTION_RESTORE_CONFIRMED);
    HOST_EXPECT(rollback.state == BOOT_METADATA_STATE_ROLLBACK_PENDING);
    HOST_EXPECT(rollback.trial_attempts == BOOT_POLICY_TRIAL_ATTEMPT_LIMIT);
    HOST_EXPECT(BootPolicy_MetadataIsValid(&rollback));
    HOST_EXPECT(
        BootPolicy_SelectAction(&rollback, &candidate) ==
        BOOT_POLICY_ACTION_RESTORE_CONFIRMED
    );

    BootMetadata restored;
    HOST_EXPECT(
        BootPolicy_RecordRollbackComplete(
            &rollback,
            &confirmed,
            &restored) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(restored.state == BOOT_METADATA_STATE_CONFIRMED);
    HOST_EXPECT(restored.active_release_counter == confirmed.release_counter);
    HOST_EXPECT(restored.confirmed_image.release_counter ==
                confirmed.release_counter);
    HOST_EXPECT(restored.candidate_slot == BOOT_CANDIDATE_SLOT_NONE);
    HOST_EXPECT(!restored.recovery_available);
    HOST_EXPECT(BootPolicy_MetadataIsValid(&restored));
    return true;
}

static bool HostTestConfirmationAndRequestedRollback(void)
{
    BootMetadata pending;
    BootImageIdentity confirmed;
    BootImageIdentity candidate;
    HOST_EXPECT(HostCreatePending(
        &pending,
        &confirmed,
        &candidate));
    BootMetadata installing;
    BootMetadata trial;
    HOST_EXPECT(
        BootPolicy_RecordRecoveryVerified(&pending, &installing) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(
        BootPolicy_RecordInstallComplete(
            &installing,
            &candidate,
            &trial) == BOOT_POLICY_RESULT_SUCCESS
    );

    BootMetadata confirmed_new;
    HOST_EXPECT(
        BootPolicy_ConfirmTrial(
            &trial,
            &candidate,
            &confirmed_new) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(confirmed_new.state == BOOT_METADATA_STATE_CONFIRMED);
    HOST_EXPECT(confirmed_new.confirmed_image.release_counter ==
                candidate.release_counter);
    HOST_EXPECT(confirmed_new.active_release_counter ==
                candidate.release_counter);
    HOST_EXPECT(BootPolicy_MetadataIsValid(&confirmed_new));

    BootImageIdentity mismatch = candidate;
    mismatch.image_crc32 ^= 1U;
    BootMetadata sentinel;
    memset(&sentinel, 0x5A, sizeof(sentinel));
    BootMetadata output = sentinel;
    HOST_EXPECT(
        BootPolicy_ConfirmTrial(&trial, &mismatch, &output) ==
        BOOT_POLICY_RESULT_IDENTITY_MISMATCH
    );
    HOST_EXPECT(memcmp(&output, &sentinel, sizeof(output)) == 0);

    BootMetadata rollback;
    HOST_EXPECT(
        BootPolicy_RequestRollback(&trial, &rollback) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(rollback.state == BOOT_METADATA_STATE_ROLLBACK_PENDING);
    HOST_EXPECT(BootPolicy_MetadataIsValid(&rollback));
    HOST_EXPECT(
        BootPolicy_RequestRollback(&installing, &rollback) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(rollback.active_release_counter ==
                confirmed.release_counter);

    output = sentinel;
    HOST_EXPECT(
        BootPolicy_RecordRollbackComplete(
            &rollback,
            &candidate,
            &output) == BOOT_POLICY_RESULT_IDENTITY_MISMATCH
    );
    HOST_EXPECT(memcmp(&output, &sentinel, sizeof(output)) == 0);
    return true;
}

static bool HostTestInvalidMetadataAndRecovery(void)
{
    const BootImageIdentity confirmed =
        HostIdentity(1U, 2U, 80000U, 0x21U);
    BootMetadata metadata;
    HOST_EXPECT(
        BootPolicy_CreateFactoryConfirmed(&confirmed, &metadata) ==
        BOOT_POLICY_RESULT_SUCCESS
    );

    BootMetadata invalid = metadata;
    invalid.state = (BootMetadataState)0U;
    HOST_EXPECT(!BootPolicy_MetadataIsValid(&invalid));
    invalid = metadata;
    invalid.trial_attempts = 1U;
    HOST_EXPECT(!BootPolicy_MetadataIsValid(&invalid));
    invalid = metadata;
    invalid.recovery_available = true;
    HOST_EXPECT(!BootPolicy_MetadataIsValid(&invalid));
    invalid = metadata;
    invalid.active_release_counter++;
    HOST_EXPECT(!BootPolicy_MetadataIsValid(&invalid));
    invalid = metadata;
    invalid.candidate_slot = BOOT_CANDIDATE_SLOT_A;
    HOST_EXPECT(!BootPolicy_MetadataIsValid(&invalid));

    BootMetadata recovery;
    HOST_EXPECT(
        BootPolicy_RequireRecovery(&metadata, &recovery) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(recovery.state == BOOT_METADATA_STATE_RECOVERY_REQUIRED);
    HOST_EXPECT(BootPolicy_MetadataIsValid(&recovery));
    HOST_EXPECT(
        BootPolicy_SelectAction(&recovery, &confirmed) ==
        BOOT_POLICY_ACTION_ENTER_RECOVERY
    );

    BootMetadata output;
    memset(&output, 0xA5, sizeof(output));
    const BootMetadata sentinel = output;
    HOST_EXPECT(
        BootPolicy_RecordRecoveryVerified(&metadata, &output) ==
        BOOT_POLICY_RESULT_INVALID_STATE
    );
    HOST_EXPECT(memcmp(&output, &sentinel, sizeof(output)) == 0);
    HOST_EXPECT(
        BootPolicy_RequireRecovery(&invalid, &output) ==
        BOOT_POLICY_RESULT_INVALID_METADATA
    );
    HOST_EXPECT(memcmp(&output, &sentinel, sizeof(output)) == 0);
    HOST_EXPECT(
        BootPolicy_CreateFactoryConfirmed(NULL, &output) ==
        BOOT_POLICY_RESULT_INVALID_IDENTITY
    );
    HOST_EXPECT(
        BootPolicy_CreateFactoryConfirmed(&confirmed, NULL) ==
        BOOT_POLICY_RESULT_INVALID_ARGUMENT
    );
    HOST_EXPECT(BootPolicy_SelectAction(NULL, &confirmed) ==
                BOOT_POLICY_ACTION_ENTER_RECOVERY);
    return true;
}

static bool HostTestSuccessorGate(void)
{
    BootMetadata pending;
    BootImageIdentity confirmed;
    BootImageIdentity candidate;
    HOST_EXPECT(HostCreatePending(
        &pending,
        &confirmed,
        &candidate));
    BootMetadata factory;
    HOST_EXPECT(
        BootPolicy_CreateFactoryConfirmed(&confirmed, &factory) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(BootPolicy_IsAllowedSuccessor(&factory, &factory));
    HOST_EXPECT(BootPolicy_IsAllowedSuccessor(&factory, &pending));
    HOST_EXPECT(!BootPolicy_IsAllowedSuccessor(&pending, &factory));

    BootMetadata installing;
    BootMetadata trial;
    BootMetadata confirmed_new;
    HOST_EXPECT(
        BootPolicy_RecordRecoveryVerified(&pending, &installing) ==
        BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(BootPolicy_IsAllowedSuccessor(&pending, &installing));
    HOST_EXPECT(
        BootPolicy_RecordInstallComplete(
            &installing,
            &candidate,
            &trial) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(BootPolicy_IsAllowedSuccessor(&installing, &trial));
    HOST_EXPECT(
        BootPolicy_ConfirmTrial(
            &trial,
            &candidate,
            &confirmed_new) == BOOT_POLICY_RESULT_SUCCESS
    );
    HOST_EXPECT(BootPolicy_IsAllowedSuccessor(&trial, &confirmed_new));

    BootMetadata attempted_skip = trial;
    attempted_skip.trial_attempts = 2U;
    HOST_EXPECT(!BootPolicy_IsAllowedSuccessor(&trial, &attempted_skip));
    BootMetadata arbitrary = factory;
    arbitrary.confirmed_image.image_crc32 ^= 1U;
    HOST_EXPECT(BootPolicy_MetadataIsValid(&arbitrary));
    HOST_EXPECT(!BootPolicy_IsAllowedSuccessor(&factory, &arbitrary));
    HOST_EXPECT(!BootPolicy_IsAllowedSuccessor(NULL, &factory));
    return true;
}

static bool HostTestStrings(void)
{
    HOST_EXPECT(strcmp(
        BootPolicy_StateToString(BOOT_METADATA_STATE_CONFIRMED),
        "CONFIRMED") == 0);
    HOST_EXPECT(strcmp(
        BootPolicy_StateToString((BootMetadataState)0U),
        "UNKNOWN") == 0);
    HOST_EXPECT(strcmp(
        BootPolicy_ActionToString(BOOT_POLICY_ACTION_BOOT_TRIAL),
        "BOOT_TRIAL") == 0);
    HOST_EXPECT(strcmp(
        BootPolicy_ActionToString((BootPolicyAction)0xFFU),
        "ENTER_RECOVERY") == 0);
    HOST_EXPECT(strcmp(
        BootPolicy_ResultToString(
            BOOT_POLICY_RESULT_ROLLBACK_REJECTED),
        "ROLLBACK_REJECTED") == 0);
    HOST_EXPECT(strcmp(
        BootPolicy_ResultToString((BootPolicyResult)0xFFU),
        "UNKNOWN") == 0);
    return true;
}

int main(void)
{
    if (!HostTestIdentityValidation() ||
        !HostTestFactoryAndInstallPolicy() ||
        !HostTestCompleteLifecycle() ||
        !HostTestConfirmationAndRequestedRollback() ||
        !HostTestInvalidMetadataAndRecovery() ||
        !HostTestSuccessorGate() ||
        !HostTestStrings())
    {
        return 1;
    }

    printf("Boot policy host tests: PASS assertions=%lu\n",
           (unsigned long)assertion_count);
    return 0;
}
