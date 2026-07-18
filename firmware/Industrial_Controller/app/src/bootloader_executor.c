/**
 * @file bootloader_executor.c
 * @brief Implements the durable authenticated boot action sequence.
 */

#include "bootloader_executor.h"

#include "boot_jump.h"
#include "boot_policy.h"

#include <limits.h>
#include <string.h>

#ifndef BOOTLOADER_EXECUTOR_COUNTER_MAX
#define BOOTLOADER_EXECUTOR_COUNTER_MAX UINT32_MAX
#endif

typedef enum
{
    BOOTLOADER_FLOW_NONE = 0,
    BOOTLOADER_FLOW_CONFIRMED,
    BOOTLOADER_FLOW_INSTALL_PENDING,
    BOOTLOADER_FLOW_INSTALLING,
    BOOTLOADER_FLOW_TRIAL,
    BOOTLOADER_FLOW_ROLLBACK
} BootloaderFlow;

static BootloaderExecutorPort executor_port;
static BootloaderExecutorSnapshot executor_snapshot;
static BootMetadata active_metadata;
static BootloaderFlow active_flow;
static StagedImageManifest active_manifest;
static uint32_t active_generation;
static BootImageIdentity expected_identity;

static void BootloaderExecutor_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)BOOTLOADER_EXECUTOR_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static bool BootloaderExecutor_PortIsValid(
    const BootloaderExecutorPort *port
)
{
    return (port != NULL) &&
           (port->load_metadata != NULL) &&
           (port->store_metadata != NULL) &&
           (port->get_staged_manifest != NULL) &&
           (port->get_recovery_manifest != NULL) &&
           (port->start_authentication != NULL) &&
           (port->process_authentication != NULL) &&
           (port->get_authentication_status != NULL) &&
           (port->start_recovery_create != NULL) &&
           (port->process_recovery_create != NULL) &&
           (port->get_recovery_create_status != NULL) &&
           (port->start_internal_program != NULL) &&
           (port->process_internal_program != NULL) &&
           (port->get_internal_program_status != NULL) &&
           (port->read_application_vectors != NULL) &&
           (port->request_jump != NULL);
}

static void BootloaderExecutor_EnterState(BootloaderExecutorState state)
{
    executor_snapshot.state = state;
    executor_snapshot.operation_started = false;
    executor_snapshot.last_result = BOOTLOADER_EXECUTOR_RESULT_IN_PROGRESS;
}

static bool BootloaderExecutor_Store(const BootMetadata *metadata)
{
    BootloaderExecutor_Increment(&executor_snapshot.metadata_store_attempts);
    if (!executor_port.store_metadata(metadata, executor_port.context))
    {
        return false;
    }
    active_metadata = *metadata;
    executor_snapshot.metadata_state = metadata->state;
    BootloaderExecutor_Increment(&executor_snapshot.metadata_stores);
    return true;
}

static void BootloaderExecutor_EnterRecovery(
    BootloaderExecutorResult result
)
{
    if (executor_snapshot.metadata_loaded &&
        BootPolicy_MetadataIsValid(&active_metadata) &&
        (active_metadata.state != BOOT_METADATA_STATE_RECOVERY_REQUIRED))
    {
        BootMetadata recovery;
        if (BootPolicy_RequireRecovery(&active_metadata, &recovery) ==
            BOOT_POLICY_RESULT_SUCCESS)
        {
            (void)BootloaderExecutor_Store(&recovery);
        }
    }

    executor_snapshot.operation_started = false;
    executor_snapshot.state = BOOTLOADER_EXECUTOR_STATE_RECOVERY_HOLD;
    executor_snapshot.last_result = result;
    BootloaderExecutor_Increment(&executor_snapshot.recovery_entries);
    BootloaderExecutor_Increment(&executor_snapshot.failures);
}

static bool BootloaderExecutor_ManifestMatches(
    const StagedImageManifest *manifest,
    const BootImageIdentity *identity
)
{
    return (manifest != NULL) && (identity != NULL) &&
           (manifest->target_id == identity->product_id) &&
           (manifest->firmware_version == identity->release_counter) &&
           (manifest->image_length == identity->image_length) &&
           (manifest->image_crc32 == identity->image_crc32) &&
           (memcmp(manifest->image_sha256,
                   identity->image_sha256,
                   BOOT_IMAGE_SHA256_LENGTH) == 0);
}

static BootloaderImageSource BootloaderExecutor_SourceForSlot(
    BootCandidateSlot slot
)
{
    return (slot == BOOT_CANDIDATE_SLOT_A) ?
        BOOTLOADER_IMAGE_SOURCE_STAGING_A :
        BOOTLOADER_IMAGE_SOURCE_STAGING_B;
}

static StagedImageSlot BootloaderExecutor_StagedSlot(
    BootCandidateSlot slot
)
{
    return (slot == BOOT_CANDIDATE_SLOT_A) ?
        STAGED_IMAGE_SLOT_A : STAGED_IMAGE_SLOT_B;
}

static bool BootloaderExecutor_SelectCandidateDescriptor(void)
{
    StagedImageManifest manifest;
    uint32_t generation;

    if ((active_metadata.candidate_slot != BOOT_CANDIDATE_SLOT_A) &&
        (active_metadata.candidate_slot != BOOT_CANDIDATE_SLOT_B))
    {
        return false;
    }
    if (!executor_port.get_staged_manifest(
            BootloaderExecutor_StagedSlot(active_metadata.candidate_slot),
            &manifest,
            &generation,
            executor_port.context) ||
        (generation != active_metadata.candidate_generation) ||
        !BootloaderExecutor_ManifestMatches(
            &manifest,
            &active_metadata.candidate_image))
    {
        return false;
    }

    active_manifest = manifest;
    active_generation = generation;
    executor_snapshot.active_source =
        BootloaderExecutor_SourceForSlot(active_metadata.candidate_slot);
    return true;
}

static bool BootloaderExecutor_SelectRecoveryDescriptor(void)
{
    StagedImageManifest manifest;
    uint32_t generation;

    if (!executor_port.get_recovery_manifest(
            &manifest,
            &generation,
            executor_port.context) ||
        !BootloaderExecutor_ManifestMatches(
            &manifest,
            &active_metadata.confirmed_image))
    {
        return false;
    }
    active_manifest = manifest;
    active_generation = generation;
    executor_snapshot.active_source = BOOTLOADER_IMAGE_SOURCE_RECOVERY;
    return true;
}

static bool BootloaderExecutor_SelectConfirmedDescriptor(void)
{
    StagedImageManifest manifest;
    uint32_t generation;

    if (executor_port.get_staged_manifest(
            STAGED_IMAGE_SLOT_A,
            &manifest,
            &generation,
            executor_port.context) &&
        BootloaderExecutor_ManifestMatches(
            &manifest,
            &active_metadata.confirmed_image))
    {
        active_manifest = manifest;
        active_generation = generation;
        return true;
    }
    if (executor_port.get_staged_manifest(
            STAGED_IMAGE_SLOT_B,
            &manifest,
            &generation,
            executor_port.context) &&
        BootloaderExecutor_ManifestMatches(
            &manifest,
            &active_metadata.confirmed_image))
    {
        active_manifest = manifest;
        active_generation = generation;
        return true;
    }
    if (executor_port.get_recovery_manifest(
            &manifest,
            &generation,
            executor_port.context) &&
        BootloaderExecutor_ManifestMatches(
            &manifest,
            &active_metadata.confirmed_image))
    {
        active_manifest = manifest;
        active_generation = generation;
        return true;
    }
    return false;
}

static bool BootloaderExecutor_StartAuthentication(
    BootloaderImageSource source,
    const BootImageIdentity *expected
)
{
    if (!executor_port.start_authentication(
            source,
            &active_manifest,
            active_generation,
            executor_port.context))
    {
        return false;
    }
    expected_identity = *expected;
    executor_snapshot.active_source = source;
    executor_snapshot.operation_started = true;
    BootloaderExecutor_Increment(&executor_snapshot.authentication_starts);
    return true;
}

static bool BootloaderExecutor_PollAuthentication(void)
{
    BootImageIdentity identity;
    executor_port.process_authentication(executor_port.context);
    const BootloaderOperationStatus status =
        executor_port.get_authentication_status(
            &identity,
            executor_port.context
        );
    if ((status == BOOTLOADER_OPERATION_IDLE) ||
        (status == BOOTLOADER_OPERATION_BUSY))
    {
        return false;
    }
    executor_snapshot.operation_started = false;
    if ((status != BOOTLOADER_OPERATION_SUCCESS) ||
        !BootPolicy_ImageIdentityIsEqual(&identity, &expected_identity))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED
        );
        return false;
    }
    BootloaderExecutor_Increment(&executor_snapshot.authenticated_images);
    return true;
}

static void BootloaderExecutor_ProcessCandidateAuthentication(void)
{
    if (!executor_snapshot.operation_started)
    {
        if (!BootloaderExecutor_SelectCandidateDescriptor() ||
            !BootloaderExecutor_StartAuthentication(
                executor_snapshot.active_source,
                &active_metadata.candidate_image))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_DESCRIPTOR_MISMATCH
            );
        }
        return;
    }
    if (!BootloaderExecutor_PollAuthentication())
    {
        return;
    }

    if (active_flow == BOOTLOADER_FLOW_INSTALL_PENDING)
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CONFIRMED_INTERNAL
        );
    }
    else
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY
        );
    }
}

static void BootloaderExecutor_ProcessConfirmedInternalAuthentication(void)
{
    if (!executor_snapshot.operation_started)
    {
        if (!BootloaderExecutor_SelectConfirmedDescriptor())
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_DESCRIPTOR_NOT_FOUND
            );
            return;
        }
        if (!BootloaderExecutor_StartAuthentication(
                BOOTLOADER_IMAGE_SOURCE_INTERNAL,
                &active_metadata.confirmed_image))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED
            );
        }
        return;
    }
    if (!BootloaderExecutor_PollAuthentication())
    {
        return;
    }

    if (active_flow == BOOTLOADER_FLOW_CONFIRMED)
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_VALIDATING_JUMP
        );
    }
    else if (BootloaderExecutor_SelectRecoveryDescriptor())
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY
        );
    }
    else
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_CREATING_RECOVERY
        );
    }
}

static void BootloaderExecutor_ProcessRecoveryCreate(uint32_t now_ms)
{
    if (!executor_snapshot.operation_started)
    {
        if (!executor_port.start_recovery_create(
                &active_manifest,
                active_generation,
                executor_port.context))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_RECOVERY_CREATE_FAILED
            );
            return;
        }
        executor_snapshot.operation_started = true;
        BootloaderExecutor_Increment(&executor_snapshot.recovery_create_starts);
        return;
    }

    executor_port.process_recovery_create(now_ms, executor_port.context);
    const BootloaderOperationStatus status =
        executor_port.get_recovery_create_status(executor_port.context);
    if ((status == BOOTLOADER_OPERATION_IDLE) ||
        (status == BOOTLOADER_OPERATION_BUSY))
    {
        return;
    }
    executor_snapshot.operation_started = false;
    if (status != BOOTLOADER_OPERATION_SUCCESS)
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_RECOVERY_CREATE_FAILED
        );
        return;
    }
    BootloaderExecutor_Increment(&executor_snapshot.recovery_creations);
    BootloaderExecutor_EnterState(
        BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY
    );
}

static void BootloaderExecutor_ProcessRecoveryAuthentication(void)
{
    if (!executor_snapshot.operation_started)
    {
        if (!BootloaderExecutor_SelectRecoveryDescriptor() ||
            !BootloaderExecutor_StartAuthentication(
                BOOTLOADER_IMAGE_SOURCE_RECOVERY,
                &active_metadata.confirmed_image))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED
            );
        }
        return;
    }
    if (!BootloaderExecutor_PollAuthentication())
    {
        return;
    }

    if (active_flow == BOOTLOADER_FLOW_INSTALL_PENDING)
    {
        BootMetadata installing;
        if ((BootPolicy_RecordRecoveryVerified(
                 &active_metadata,
                 &installing) != BOOT_POLICY_RESULT_SUCCESS) ||
            !BootloaderExecutor_Store(&installing))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_METADATA_STORE_FAILED
            );
            return;
        }
        active_flow = BOOTLOADER_FLOW_INSTALLING;
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_CANDIDATE
        );
    }
    else if (active_flow == BOOTLOADER_FLOW_INSTALLING)
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_CANDIDATE
        );
    }
    else
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_ROLLBACK
        );
    }
}

static void BootloaderExecutor_ProcessInternalProgram(
    BootloaderImageSource source,
    uint32_t image_length,
    BootloaderExecutorState next_state
)
{
    if (!executor_snapshot.operation_started)
    {
        if (!executor_port.start_internal_program(
                source,
                image_length,
                executor_port.context))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_INTERNAL_PROGRAM_FAILED
            );
            return;
        }
        executor_snapshot.operation_started = true;
        executor_snapshot.active_source = source;
        BootloaderExecutor_Increment(&executor_snapshot.internal_program_starts);
        return;
    }

    executor_port.process_internal_program(executor_port.context);
    const BootloaderOperationStatus status =
        executor_port.get_internal_program_status(executor_port.context);
    if ((status == BOOTLOADER_OPERATION_IDLE) ||
        (status == BOOTLOADER_OPERATION_BUSY))
    {
        return;
    }
    executor_snapshot.operation_started = false;
    if (status != BOOTLOADER_OPERATION_SUCCESS)
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_INTERNAL_PROGRAM_FAILED
        );
        return;
    }
    BootloaderExecutor_Increment(&executor_snapshot.internal_programs);
    BootloaderExecutor_EnterState(next_state);
}

static void BootloaderExecutor_ProcessCandidateInternalAuthentication(void)
{
    if (!executor_snapshot.operation_started)
    {
        if (!BootloaderExecutor_SelectCandidateDescriptor() ||
            !BootloaderExecutor_StartAuthentication(
                BOOTLOADER_IMAGE_SOURCE_INTERNAL,
                &active_metadata.candidate_image))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED
            );
        }
        return;
    }
    if (!BootloaderExecutor_PollAuthentication())
    {
        return;
    }

    BootMetadata trial;
    if ((BootPolicy_RecordInstallComplete(
             &active_metadata,
             &active_metadata.candidate_image,
             &trial) != BOOT_POLICY_RESULT_SUCCESS) ||
        !BootloaderExecutor_Store(&trial))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_METADATA_STORE_FAILED
        );
        return;
    }
    active_flow = BOOTLOADER_FLOW_TRIAL;
    BootloaderExecutor_EnterState(
        BOOTLOADER_EXECUTOR_STATE_PREPARING_TRIAL
    );
}

static void BootloaderExecutor_ProcessTrialInternalAuthentication(void)
{
    if (!executor_snapshot.operation_started)
    {
        if (!BootloaderExecutor_SelectCandidateDescriptor() ||
            !BootloaderExecutor_StartAuthentication(
                BOOTLOADER_IMAGE_SOURCE_INTERNAL,
                &active_metadata.candidate_image))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED
            );
        }
        return;
    }
    if (BootloaderExecutor_PollAuthentication())
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_PREPARING_TRIAL
        );
    }
}

static void BootloaderExecutor_ProcessPrepareTrial(void)
{
    BootMetadata next;
    BootPolicyAction action;
    BootloaderExecutor_Increment(&executor_snapshot.trial_preparations);

    if ((BootPolicy_PrepareTrialBoot(
             &active_metadata,
             &next,
             &action) != BOOT_POLICY_RESULT_SUCCESS) ||
        !BootloaderExecutor_Store(&next))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_METADATA_STORE_FAILED
        );
        return;
    }

    if (action == BOOT_POLICY_ACTION_BOOT_TRIAL)
    {
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_VALIDATING_JUMP
        );
    }
    else if (action == BOOT_POLICY_ACTION_RESTORE_CONFIRMED)
    {
        active_flow = BOOTLOADER_FLOW_ROLLBACK;
        BootloaderExecutor_EnterState(
            BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY
        );
    }
    else
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_POLICY_FAILED
        );
    }
}

static void BootloaderExecutor_ProcessRollbackInternalAuthentication(void)
{
    if (!executor_snapshot.operation_started)
    {
        if (!BootloaderExecutor_SelectRecoveryDescriptor() ||
            !BootloaderExecutor_StartAuthentication(
                BOOTLOADER_IMAGE_SOURCE_INTERNAL,
                &active_metadata.confirmed_image))
        {
            BootloaderExecutor_EnterRecovery(
                BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED
            );
        }
        return;
    }
    if (!BootloaderExecutor_PollAuthentication())
    {
        return;
    }

    BootMetadata confirmed;
    if ((BootPolicy_RecordRollbackComplete(
             &active_metadata,
             &active_metadata.confirmed_image,
             &confirmed) != BOOT_POLICY_RESULT_SUCCESS) ||
        !BootloaderExecutor_Store(&confirmed))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_METADATA_STORE_FAILED
        );
        return;
    }
    active_flow = BOOTLOADER_FLOW_CONFIRMED;
    BootloaderExecutor_EnterState(
        BOOTLOADER_EXECUTOR_STATE_VALIDATING_JUMP
    );
}

static void BootloaderExecutor_ProcessJump(void)
{
    uint32_t initial_msp;
    uint32_t reset_handler;
    BootloaderExecutor_Increment(&executor_snapshot.jump_validations);

    if (!executor_port.read_application_vectors(
            &initial_msp,
            &reset_handler,
            executor_port.context))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_VECTOR_READ_FAILED
        );
        return;
    }
    const BootImageIdentity *active_identity =
        (active_metadata.state == BOOT_METADATA_STATE_TRIAL) ?
            &active_metadata.candidate_image :
            &active_metadata.confirmed_image;
    if (!BootJump_ValidateVectors(
            initial_msp,
            reset_handler,
            active_identity->image_length))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_VECTOR_INVALID
        );
        return;
    }

    executor_snapshot.state = BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED;
    executor_snapshot.last_result = BOOTLOADER_EXECUTOR_RESULT_JUMP_REQUESTED;
    BootloaderExecutor_Increment(&executor_snapshot.jump_requests);
    if (!executor_port.request_jump(
            initial_msp,
            reset_handler,
            executor_port.context))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_JUMP_REJECTED
        );
    }
}

bool BootloaderExecutor_Init(const BootloaderExecutorPort *port)
{
    memset(&executor_port, 0, sizeof(executor_port));
    memset(&executor_snapshot, 0, sizeof(executor_snapshot));
    memset(&active_metadata, 0, sizeof(active_metadata));
    memset(&active_manifest, 0, sizeof(active_manifest));
    memset(&expected_identity, 0, sizeof(expected_identity));
    active_generation = 0U;
    active_flow = BOOTLOADER_FLOW_NONE;
    executor_snapshot.initialized = true;
    executor_snapshot.state = BOOTLOADER_EXECUTOR_STATE_DISABLED;

    if (!BootloaderExecutor_PortIsValid(port))
    {
        executor_snapshot.last_result =
            BOOTLOADER_EXECUTOR_RESULT_INVALID_CONFIGURATION;
        return false;
    }
    executor_port = *port;

    BootloaderExecutor_Increment(&executor_snapshot.metadata_loads);
    if (!executor_port.load_metadata(
            &active_metadata,
            executor_port.context))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_METADATA_LOAD_FAILED
        );
        return false;
    }
    if (!BootPolicy_MetadataIsValid(&active_metadata))
    {
        BootloaderExecutor_EnterRecovery(
            BOOTLOADER_EXECUTOR_RESULT_INVALID_METADATA
        );
        return false;
    }

    executor_snapshot.metadata_loaded = true;
    executor_snapshot.metadata_state = active_metadata.state;
    BootloaderExecutor_EnterState(
        BOOTLOADER_EXECUTOR_STATE_SELECTING_ACTION
    );
    return true;
}

static void BootloaderExecutor_SelectAction(void)
{
    switch (active_metadata.state)
    {
        case BOOT_METADATA_STATE_CONFIRMED:
            active_flow = BOOTLOADER_FLOW_CONFIRMED;
            BootloaderExecutor_EnterState(
                BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CONFIRMED_INTERNAL
            );
            break;
        case BOOT_METADATA_STATE_INSTALL_PENDING:
            active_flow = BOOTLOADER_FLOW_INSTALL_PENDING;
            BootloaderExecutor_EnterState(
                BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE
            );
            break;
        case BOOT_METADATA_STATE_INSTALLING:
            active_flow = BOOTLOADER_FLOW_INSTALLING;
            BootloaderExecutor_EnterState(
                BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE
            );
            break;
        case BOOT_METADATA_STATE_TRIAL:
            active_flow = BOOTLOADER_FLOW_TRIAL;
            BootloaderExecutor_EnterState(
                BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_TRIAL_INTERNAL
            );
            break;
        case BOOT_METADATA_STATE_ROLLBACK_PENDING:
            active_flow = BOOTLOADER_FLOW_ROLLBACK;
            BootloaderExecutor_EnterState(
                BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY
            );
            break;
        case BOOT_METADATA_STATE_RECOVERY_REQUIRED:
        default:
            executor_snapshot.state =
                BOOTLOADER_EXECUTOR_STATE_RECOVERY_HOLD;
            executor_snapshot.last_result =
                BOOTLOADER_EXECUTOR_RESULT_RECOVERY_HOLD;
            BootloaderExecutor_Increment(&executor_snapshot.recovery_entries);
            break;
    }
}

void BootloaderExecutor_Process(uint32_t now_ms)
{
    BootloaderExecutor_Increment(&executor_snapshot.process_calls);

    switch (executor_snapshot.state)
    {
        case BOOTLOADER_EXECUTOR_STATE_SELECTING_ACTION:
            BootloaderExecutor_SelectAction();
            break;
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE:
            BootloaderExecutor_ProcessCandidateAuthentication();
            break;
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CONFIRMED_INTERNAL:
            BootloaderExecutor_ProcessConfirmedInternalAuthentication();
            break;
        case BOOTLOADER_EXECUTOR_STATE_CREATING_RECOVERY:
            BootloaderExecutor_ProcessRecoveryCreate(now_ms);
            break;
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY:
            BootloaderExecutor_ProcessRecoveryAuthentication();
            break;
        case BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_CANDIDATE:
            BootloaderExecutor_ProcessInternalProgram(
                BootloaderExecutor_SourceForSlot(
                    active_metadata.candidate_slot),
                active_metadata.candidate_image.image_length,
                BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE_INTERNAL
            );
            break;
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE_INTERNAL:
            BootloaderExecutor_ProcessCandidateInternalAuthentication();
            break;
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_TRIAL_INTERNAL:
            BootloaderExecutor_ProcessTrialInternalAuthentication();
            break;
        case BOOTLOADER_EXECUTOR_STATE_PREPARING_TRIAL:
            BootloaderExecutor_ProcessPrepareTrial();
            break;
        case BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_ROLLBACK:
            BootloaderExecutor_ProcessInternalProgram(
                BOOTLOADER_IMAGE_SOURCE_RECOVERY,
                active_metadata.confirmed_image.image_length,
                BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_ROLLBACK_INTERNAL
            );
            break;
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_ROLLBACK_INTERNAL:
            BootloaderExecutor_ProcessRollbackInternalAuthentication();
            break;
        case BOOTLOADER_EXECUTOR_STATE_VALIDATING_JUMP:
            BootloaderExecutor_ProcessJump();
            break;
        default:
            break;
    }
}

bool BootloaderExecutor_GetSnapshot(BootloaderExecutorSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = executor_snapshot;
    return true;
}

const char *BootloaderExecutor_StateToString(BootloaderExecutorState state)
{
    switch (state)
    {
        case BOOTLOADER_EXECUTOR_STATE_DISABLED:
            return "DISABLED";
        case BOOTLOADER_EXECUTOR_STATE_SELECTING_ACTION:
            return "SELECTING_ACTION";
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE:
            return "AUTHENTICATING_CANDIDATE";
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CONFIRMED_INTERNAL:
            return "AUTHENTICATING_CONFIRMED_INTERNAL";
        case BOOTLOADER_EXECUTOR_STATE_CREATING_RECOVERY:
            return "CREATING_RECOVERY";
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY:
            return "AUTHENTICATING_RECOVERY";
        case BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_CANDIDATE:
            return "PROGRAMMING_CANDIDATE";
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE_INTERNAL:
            return "AUTHENTICATING_CANDIDATE_INTERNAL";
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_TRIAL_INTERNAL:
            return "AUTHENTICATING_TRIAL_INTERNAL";
        case BOOTLOADER_EXECUTOR_STATE_PREPARING_TRIAL:
            return "PREPARING_TRIAL";
        case BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_ROLLBACK:
            return "PROGRAMMING_ROLLBACK";
        case BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_ROLLBACK_INTERNAL:
            return "AUTHENTICATING_ROLLBACK_INTERNAL";
        case BOOTLOADER_EXECUTOR_STATE_VALIDATING_JUMP:
            return "VALIDATING_JUMP";
        case BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED:
            return "JUMP_REQUESTED";
        case BOOTLOADER_EXECUTOR_STATE_RECOVERY_HOLD:
            return "RECOVERY_HOLD";
        default:
            return "UNKNOWN";
    }
}

const char *BootloaderExecutor_ResultToString(BootloaderExecutorResult result)
{
    switch (result)
    {
        case BOOTLOADER_EXECUTOR_RESULT_NONE:
            return "NONE";
        case BOOTLOADER_EXECUTOR_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";
        case BOOTLOADER_EXECUTOR_RESULT_JUMP_REQUESTED:
            return "JUMP_REQUESTED";
        case BOOTLOADER_EXECUTOR_RESULT_RECOVERY_HOLD:
            return "RECOVERY_HOLD";
        case BOOTLOADER_EXECUTOR_RESULT_INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case BOOTLOADER_EXECUTOR_RESULT_METADATA_LOAD_FAILED:
            return "METADATA_LOAD_FAILED";
        case BOOTLOADER_EXECUTOR_RESULT_INVALID_METADATA:
            return "INVALID_METADATA";
        case BOOTLOADER_EXECUTOR_RESULT_DESCRIPTOR_NOT_FOUND:
            return "DESCRIPTOR_NOT_FOUND";
        case BOOTLOADER_EXECUTOR_RESULT_DESCRIPTOR_MISMATCH:
            return "DESCRIPTOR_MISMATCH";
        case BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED:
            return "AUTHENTICATION_FAILED";
        case BOOTLOADER_EXECUTOR_RESULT_RECOVERY_CREATE_FAILED:
            return "RECOVERY_CREATE_FAILED";
        case BOOTLOADER_EXECUTOR_RESULT_INTERNAL_PROGRAM_FAILED:
            return "INTERNAL_PROGRAM_FAILED";
        case BOOTLOADER_EXECUTOR_RESULT_POLICY_FAILED:
            return "POLICY_FAILED";
        case BOOTLOADER_EXECUTOR_RESULT_METADATA_STORE_FAILED:
            return "METADATA_STORE_FAILED";
        case BOOTLOADER_EXECUTOR_RESULT_VECTOR_READ_FAILED:
            return "VECTOR_READ_FAILED";
        case BOOTLOADER_EXECUTOR_RESULT_VECTOR_INVALID:
            return "VECTOR_INVALID";
        case BOOTLOADER_EXECUTOR_RESULT_JUMP_REJECTED:
            return "JUMP_REJECTED";
        default:
            return "UNKNOWN";
    }
}
