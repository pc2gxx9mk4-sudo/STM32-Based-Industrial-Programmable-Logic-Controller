/**
 * @file bootloader_executor_host_test.c
 * @brief Integrates boot action policy with fully mocked destructive ports.
 */

#include "bootloader_executor.h"

#include "boot_jump.h"
#include "boot_policy.h"
#include "signed_image_verifier.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct
{
    BootMetadata metadata;
    bool metadata_available;
    bool store_succeeds;
    StagedImageManifest staged[STAGED_IMAGE_SLOT_COUNT];
    uint32_t staged_generation[STAGED_IMAGE_SLOT_COUNT];
    bool staged_available[STAGED_IMAGE_SLOT_COUNT];
    StagedImageManifest recovery;
    uint32_t recovery_generation;
    bool recovery_available;
    BootloaderImageSource authentication_source;
    StagedImageManifest authentication_manifest;
    bool authentication_started;
    bool authentication_start_succeeds;
    bool authentication_status_succeeds;
    bool authentication_identity_mismatch;
    bool recovery_create_started;
    bool recovery_create_succeeds;
    StagedImageManifest recovery_create_manifest;
    uint32_t recovery_create_generation;
    bool internal_program_started;
    bool internal_program_succeeds;
    BootloaderImageSource internal_program_source;
    uint32_t internal_program_length;
    bool vector_read_succeeds;
    uint32_t initial_msp;
    uint32_t reset_handler;
    bool jump_succeeds;
    uint32_t load_calls;
    uint32_t store_calls;
    uint32_t authentication_starts;
    uint32_t recovery_create_starts;
    uint32_t internal_program_starts;
    uint32_t vector_reads;
    uint32_t jump_calls;
    char event_log[128];
    size_t event_length;
} FakePort;

static uint32_t assertion_count;

#define EXPECT(condition)                                                    \
    do                                                                       \
    {                                                                        \
        assertion_count++;                                                   \
        if (!(condition))                                                    \
        {                                                                    \
            (void)fprintf(stderr,                                            \
                          "FAIL %s:%d: %s\n",                              \
                          __FILE__,                                          \
                          __LINE__,                                          \
                          #condition);                                       \
            return false;                                                    \
        }                                                                    \
    } while (0)

static void Log(FakePort *port, char event)
{
    if (port->event_length < sizeof(port->event_log) - 1U)
    {
        port->event_log[port->event_length++] = event;
        port->event_log[port->event_length] = '\0';
    }
}

static BootImageIdentity Identity(uint32_t release, uint8_t seed)
{
    BootImageIdentity identity;
    memset(&identity, 0, sizeof(identity));
    identity.product_id = 1U;
    identity.release_counter = release;
    identity.image_length = 4096U + release;
    identity.image_crc32 = 0x10200000UL ^ release;
    for (size_t index = 0U; index < sizeof(identity.image_sha256); index++)
    {
        identity.image_sha256[index] = (uint8_t)(seed + index);
    }
    return identity;
}

static StagedImageManifest Manifest(const BootImageIdentity *identity)
{
    StagedImageManifest manifest;
    memset(&manifest, 0, sizeof(manifest));
    manifest.signature_algorithm = SIGNED_IMAGE_ALGORITHM_ED25519;
    manifest.signing_key_id = 1U;
    manifest.firmware_version = identity->release_counter;
    manifest.target_id = identity->product_id;
    manifest.image_length = identity->image_length;
    manifest.image_crc32 = identity->image_crc32;
    memcpy(manifest.image_sha256,
           identity->image_sha256,
           sizeof(manifest.image_sha256));
    memset(manifest.signature, 0x5A, sizeof(manifest.signature));
    return manifest;
}

static BootImageIdentity IdentityFromManifest(
    const StagedImageManifest *manifest
)
{
    BootImageIdentity identity;
    memset(&identity, 0, sizeof(identity));
    identity.product_id = manifest->target_id;
    identity.release_counter = manifest->firmware_version;
    identity.image_length = manifest->image_length;
    identity.image_crc32 = manifest->image_crc32;
    memcpy(identity.image_sha256,
           manifest->image_sha256,
           sizeof(identity.image_sha256));
    return identity;
}

static BootMetadata PendingMetadata(
    BootImageIdentity *confirmed,
    BootImageIdentity *candidate
)
{
    BootMetadata factory;
    BootMetadata pending;
    *confirmed = Identity(10U, 0x10U);
    *candidate = Identity(11U, 0x60U);
    memset(&pending, 0, sizeof(pending));
    if ((BootPolicy_CreateFactoryConfirmed(confirmed, &factory) !=
         BOOT_POLICY_RESULT_SUCCESS) ||
        (BootPolicy_RequestInstall(&factory,
                                   candidate,
                                   BOOT_CANDIDATE_SLOT_B,
                                   7U,
                                   &pending) != BOOT_POLICY_RESULT_SUCCESS))
    {
        (void)fprintf(stderr, "Unable to create metadata fixture\n");
    }
    return pending;
}

static FakePort BasePort(const BootMetadata *metadata)
{
    FakePort port;
    memset(&port, 0, sizeof(port));
    port.metadata = *metadata;
    port.metadata_available = true;
    port.store_succeeds = true;
    port.authentication_start_succeeds = true;
    port.authentication_status_succeeds = true;
    port.recovery_create_succeeds = true;
    port.internal_program_succeeds = true;
    port.vector_read_succeeds = true;
    port.initial_msp = BOOT_SRAM_END_ADDRESS;
    const BootImageIdentity *active =
        (metadata->state == BOOT_METADATA_STATE_TRIAL) ?
            &metadata->candidate_image : &metadata->confirmed_image;
    port.reset_handler = (BOOT_APPLICATION_BASE_ADDRESS +
                          active->image_length - 2U) | 1U;
    port.jump_succeeds = true;
    return port;
}

static bool LoadMetadata(BootMetadata *metadata, void *context)
{
    FakePort *port = context;
    port->load_calls++;
    Log(port, 'L');
    if (!port->metadata_available || (metadata == NULL))
    {
        return false;
    }
    *metadata = port->metadata;
    return true;
}

static bool StoreMetadata(const BootMetadata *metadata, void *context)
{
    FakePort *port = context;
    port->store_calls++;
    Log(port, 'S');
    if (!port->store_succeeds || (metadata == NULL))
    {
        return false;
    }
    port->metadata = *metadata;
    return true;
}

static bool GetStagedManifest(
    StagedImageSlot slot,
    StagedImageManifest *manifest,
    uint32_t *generation,
    void *context
)
{
    FakePort *port = context;
    if ((manifest == NULL) || (generation == NULL) ||
        ((slot != STAGED_IMAGE_SLOT_A) &&
         (slot != STAGED_IMAGE_SLOT_B)) ||
        !port->staged_available[slot])
    {
        return false;
    }
    *manifest = port->staged[slot];
    *generation = port->staged_generation[slot];
    return true;
}

static bool GetRecoveryManifest(
    StagedImageManifest *manifest,
    uint32_t *generation,
    void *context
)
{
    FakePort *port = context;
    if (!port->recovery_available ||
        (manifest == NULL) || (generation == NULL))
    {
        return false;
    }
    *manifest = port->recovery;
    *generation = port->recovery_generation;
    return true;
}

static bool StartAuthentication(
    BootloaderImageSource source,
    const StagedImageManifest *manifest,
    uint32_t generation,
    void *context
)
{
    FakePort *port = context;
    (void)generation;
    port->authentication_starts++;
    port->authentication_source = source;
    if (manifest != NULL)
    {
        port->authentication_manifest = *manifest;
    }
    Log(port,
        (source == BOOTLOADER_IMAGE_SOURCE_STAGING_A) ? 'A' :
        (source == BOOTLOADER_IMAGE_SOURCE_STAGING_B) ? 'B' :
        (source == BOOTLOADER_IMAGE_SOURCE_RECOVERY) ? 'R' : 'I');
    if (!port->authentication_start_succeeds || (manifest == NULL))
    {
        return false;
    }
    port->authentication_started = true;
    return true;
}

static void ProcessAuthentication(void *context)
{
    (void)context;
}

static BootloaderOperationStatus GetAuthenticationStatus(
    BootImageIdentity *identity,
    void *context
)
{
    FakePort *port = context;
    if (!port->authentication_started)
    {
        return BOOTLOADER_OPERATION_IDLE;
    }
    port->authentication_started = false;
    if (!port->authentication_status_succeeds || (identity == NULL))
    {
        return BOOTLOADER_OPERATION_FAILED;
    }
    *identity = IdentityFromManifest(&port->authentication_manifest);
    if (port->authentication_identity_mismatch)
    {
        identity->image_crc32 ^= 1U;
    }
    return BOOTLOADER_OPERATION_SUCCESS;
}

static bool StartRecoveryCreate(
    const StagedImageManifest *manifest,
    uint32_t generation,
    void *context
)
{
    FakePort *port = context;
    port->recovery_create_starts++;
    Log(port, 'C');
    if (!port->recovery_create_succeeds || (manifest == NULL))
    {
        return false;
    }
    port->recovery_create_started = true;
    port->recovery_create_manifest = *manifest;
    port->recovery_create_generation = generation;
    return true;
}

static void ProcessRecoveryCreate(uint32_t now_ms, void *context)
{
    (void)now_ms;
    (void)context;
}

static BootloaderOperationStatus GetRecoveryCreateStatus(void *context)
{
    FakePort *port = context;
    if (!port->recovery_create_started)
    {
        return BOOTLOADER_OPERATION_IDLE;
    }
    port->recovery_create_started = false;
    port->recovery = port->recovery_create_manifest;
    port->recovery_generation = port->recovery_create_generation;
    port->recovery_available = true;
    return BOOTLOADER_OPERATION_SUCCESS;
}

static bool StartInternalProgram(
    BootloaderImageSource source,
    uint32_t length,
    void *context
)
{
    FakePort *port = context;
    port->internal_program_starts++;
    port->internal_program_source = source;
    port->internal_program_length = length;
    Log(port, (source == BOOTLOADER_IMAGE_SOURCE_RECOVERY) ? 'Q' : 'P');
    if (!port->internal_program_succeeds)
    {
        return false;
    }
    port->internal_program_started = true;
    return true;
}

static void ProcessInternalProgram(void *context)
{
    (void)context;
}

static BootloaderOperationStatus GetInternalProgramStatus(void *context)
{
    FakePort *port = context;
    if (!port->internal_program_started)
    {
        return BOOTLOADER_OPERATION_IDLE;
    }
    port->internal_program_started = false;
    return BOOTLOADER_OPERATION_SUCCESS;
}

static bool ReadVectors(
    uint32_t *initial_msp,
    uint32_t *reset_handler,
    void *context
)
{
    FakePort *port = context;
    port->vector_reads++;
    Log(port, 'V');
    if (!port->vector_read_succeeds ||
        (initial_msp == NULL) || (reset_handler == NULL))
    {
        return false;
    }
    *initial_msp = port->initial_msp;
    *reset_handler = port->reset_handler;
    return true;
}

static bool RequestJump(
    uint32_t initial_msp,
    uint32_t reset_handler,
    void *context
)
{
    FakePort *port = context;
    (void)initial_msp;
    (void)reset_handler;
    port->jump_calls++;
    Log(port, 'J');
    return port->jump_succeeds;
}

static BootloaderExecutorPort Bind(FakePort *fake)
{
    const BootloaderExecutorPort port =
    {
        .load_metadata = LoadMetadata,
        .store_metadata = StoreMetadata,
        .get_staged_manifest = GetStagedManifest,
        .get_recovery_manifest = GetRecoveryManifest,
        .start_authentication = StartAuthentication,
        .process_authentication = ProcessAuthentication,
        .get_authentication_status = GetAuthenticationStatus,
        .start_recovery_create = StartRecoveryCreate,
        .process_recovery_create = ProcessRecoveryCreate,
        .get_recovery_create_status = GetRecoveryCreateStatus,
        .start_internal_program = StartInternalProgram,
        .process_internal_program = ProcessInternalProgram,
        .get_internal_program_status = GetInternalProgramStatus,
        .read_application_vectors = ReadVectors,
        .request_jump = RequestJump,
        .context = fake
    };
    return port;
}

static BootloaderExecutorSnapshot Snapshot(void)
{
    BootloaderExecutorSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    if (!BootloaderExecutor_GetSnapshot(&snapshot))
    {
        (void)fprintf(stderr, "Snapshot failure\n");
    }
    return snapshot;
}

static BootloaderExecutorSnapshot Run(uint32_t limit)
{
    BootloaderExecutorSnapshot snapshot = Snapshot();
    for (uint32_t step = 0U;
         (step < limit) &&
         (snapshot.state != BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED) &&
         (snapshot.state != BOOTLOADER_EXECUTOR_STATE_RECOVERY_HOLD);
         step++)
    {
        BootloaderExecutor_Process(step);
        snapshot = Snapshot();
    }
    return snapshot;
}

static void AddDescriptors(
    FakePort *port,
    const BootImageIdentity *confirmed,
    const BootImageIdentity *candidate,
    bool recovery
)
{
    port->staged_available[STAGED_IMAGE_SLOT_A] = true;
    port->staged[STAGED_IMAGE_SLOT_A] = Manifest(confirmed);
    port->staged_generation[STAGED_IMAGE_SLOT_A] = 2U;
    if (candidate != NULL)
    {
        port->staged_available[STAGED_IMAGE_SLOT_B] = true;
        port->staged[STAGED_IMAGE_SLOT_B] = Manifest(candidate);
        port->staged_generation[STAGED_IMAGE_SLOT_B] = 7U;
    }
    if (recovery)
    {
        port->recovery_available = true;
        port->recovery = Manifest(confirmed);
        port->recovery_generation = 2U;
    }
}

static bool TestConfirmedBoot(void)
{
    const BootImageIdentity confirmed = Identity(10U, 0x10U);
    BootMetadata metadata;
    EXPECT(BootPolicy_CreateFactoryConfirmed(&confirmed, &metadata) ==
           BOOT_POLICY_RESULT_SUCCESS);
    FakePort fake = BasePort(&metadata);
    AddDescriptors(&fake, &confirmed, NULL, true);
    const BootloaderExecutorPort port = Bind(&fake);

    EXPECT(BootloaderExecutor_Init(&port));
    const BootloaderExecutorSnapshot snapshot = Run(20U);
    EXPECT(snapshot.state == BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED);
    EXPECT(fake.authentication_starts == 1U);
    EXPECT(fake.internal_program_starts == 0U);
    EXPECT(fake.store_calls == 0U);
    EXPECT(fake.jump_calls == 1U);
    EXPECT(strcmp(fake.event_log, "LIVJ") == 0);
    return true;
}

static bool TestCompleteInstallAndTrialAttemptOne(void)
{
    BootImageIdentity confirmed;
    BootImageIdentity candidate;
    const BootMetadata pending = PendingMetadata(&confirmed, &candidate);
    FakePort fake = BasePort(&pending);
    AddDescriptors(&fake, &confirmed, &candidate, false);
    const BootloaderExecutorPort port = Bind(&fake);

    EXPECT(BootloaderExecutor_Init(&port));
    const BootloaderExecutorSnapshot snapshot = Run(60U);
    EXPECT(snapshot.state == BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED);
    EXPECT(fake.recovery_create_starts == 1U);
    EXPECT(fake.internal_program_starts == 1U);
    EXPECT(fake.internal_program_source == BOOTLOADER_IMAGE_SOURCE_STAGING_B);
    EXPECT(fake.internal_program_length == candidate.image_length);
    EXPECT(fake.store_calls == 3U);
    EXPECT(fake.metadata.state == BOOT_METADATA_STATE_TRIAL);
    EXPECT(fake.metadata.trial_attempts == 1U);
    EXPECT(fake.jump_calls == 1U);
    EXPECT(strcmp(fake.event_log, "LBICRSPISSVJ") == 0);
    return true;
}

static bool TestResumeInstalling(void)
{
    BootImageIdentity confirmed;
    BootImageIdentity candidate;
    const BootMetadata pending = PendingMetadata(&confirmed, &candidate);
    BootMetadata installing;
    EXPECT(BootPolicy_RecordRecoveryVerified(&pending, &installing) ==
           BOOT_POLICY_RESULT_SUCCESS);
    FakePort fake = BasePort(&installing);
    AddDescriptors(&fake, &confirmed, &candidate, true);
    const BootloaderExecutorPort port = Bind(&fake);

    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(50U).state == BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED);
    EXPECT(fake.recovery_create_starts == 0U);
    EXPECT(fake.internal_program_starts == 1U);
    EXPECT(fake.store_calls == 2U);
    EXPECT(fake.metadata.state == BOOT_METADATA_STATE_TRIAL);
    EXPECT(fake.metadata.trial_attempts == 1U);
    return true;
}

static bool TestTrialLimitRollback(void)
{
    BootImageIdentity confirmed;
    BootImageIdentity candidate;
    const BootMetadata pending = PendingMetadata(&confirmed, &candidate);
    BootMetadata installing;
    BootMetadata trial;
    EXPECT(BootPolicy_RecordRecoveryVerified(&pending, &installing) ==
           BOOT_POLICY_RESULT_SUCCESS);
    EXPECT(BootPolicy_RecordInstallComplete(&installing, &candidate, &trial) ==
           BOOT_POLICY_RESULT_SUCCESS);
    for (uint8_t count = 0U; count < BOOT_POLICY_TRIAL_ATTEMPT_LIMIT; count++)
    {
        BootMetadata next;
        BootPolicyAction action;
        EXPECT(BootPolicy_PrepareTrialBoot(&trial, &next, &action) ==
               BOOT_POLICY_RESULT_SUCCESS);
        EXPECT(action == BOOT_POLICY_ACTION_BOOT_TRIAL);
        trial = next;
    }
    EXPECT(trial.trial_attempts == BOOT_POLICY_TRIAL_ATTEMPT_LIMIT);

    FakePort fake = BasePort(&trial);
    AddDescriptors(&fake, &confirmed, &candidate, true);
    fake.reset_handler = (BOOT_APPLICATION_BASE_ADDRESS +
                          confirmed.image_length - 2U) | 1U;
    const BootloaderExecutorPort port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    const BootloaderExecutorSnapshot snapshot = Run(60U);
    EXPECT(snapshot.state == BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED);
    EXPECT(fake.internal_program_starts == 1U);
    EXPECT(fake.internal_program_source == BOOTLOADER_IMAGE_SOURCE_RECOVERY);
    EXPECT(fake.store_calls == 2U);
    EXPECT(fake.metadata.state == BOOT_METADATA_STATE_CONFIRMED);
    EXPECT(fake.metadata.active_release_counter == confirmed.release_counter);
    EXPECT(fake.jump_calls == 1U);
    return true;
}

static bool TestFailClosedDependencies(void)
{
    const BootImageIdentity confirmed = Identity(10U, 0x10U);
    BootMetadata metadata;
    EXPECT(BootPolicy_CreateFactoryConfirmed(&confirmed, &metadata) ==
           BOOT_POLICY_RESULT_SUCCESS);

    BootMetadata recovery_required;
    EXPECT(BootPolicy_RequireRecovery(&metadata, &recovery_required) ==
           BOOT_POLICY_RESULT_SUCCESS);
    FakePort recovery_fake = BasePort(&recovery_required);
    BootloaderExecutorPort recovery_port = Bind(&recovery_fake);
    EXPECT(BootloaderExecutor_Init(&recovery_port));
    EXPECT(Run(2U).state == BOOTLOADER_EXECUTOR_STATE_RECOVERY_HOLD);
    EXPECT(recovery_fake.store_calls == 0U);
    EXPECT(recovery_fake.internal_program_starts == 0U);
    EXPECT(recovery_fake.jump_calls == 0U);

    FakePort fake = BasePort(&metadata);
    fake.metadata_available = false;
    BootloaderExecutorPort port = Bind(&fake);
    EXPECT(!BootloaderExecutor_Init(&port));
    EXPECT(Snapshot().state == BOOTLOADER_EXECUTOR_STATE_RECOVERY_HOLD);
    EXPECT(fake.internal_program_starts == 0U && fake.jump_calls == 0U);

    fake = BasePort(&metadata);
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(10U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_DESCRIPTOR_NOT_FOUND);
    EXPECT(fake.internal_program_starts == 0U && fake.jump_calls == 0U);

    fake = BasePort(&metadata);
    AddDescriptors(&fake, &confirmed, NULL, true);
    fake.authentication_status_succeeds = false;
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(10U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED);
    EXPECT(fake.internal_program_starts == 0U && fake.jump_calls == 0U);

    BootImageIdentity candidate;
    BootMetadata pending = PendingMetadata(&metadata.confirmed_image, &candidate);
    fake = BasePort(&pending);
    AddDescriptors(&fake, &pending.confirmed_image, &candidate, false);
    fake.recovery_create_succeeds = false;
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(30U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_RECOVERY_CREATE_FAILED);
    EXPECT(fake.internal_program_starts == 0U && fake.jump_calls == 0U);

    fake = BasePort(&pending);
    AddDescriptors(&fake, &pending.confirmed_image, &candidate, true);
    fake.store_succeeds = false;
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(30U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_METADATA_STORE_FAILED);
    EXPECT(fake.internal_program_starts == 0U && fake.jump_calls == 0U);

    fake = BasePort(&pending);
    AddDescriptors(&fake, &pending.confirmed_image, &candidate, true);
    fake.internal_program_succeeds = false;
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(30U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_INTERNAL_PROGRAM_FAILED);
    EXPECT(fake.jump_calls == 0U);

    fake = BasePort(&metadata);
    AddDescriptors(&fake, &metadata.confirmed_image, NULL, true);
    fake.vector_read_succeeds = false;
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(20U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_VECTOR_READ_FAILED);
    EXPECT(fake.jump_calls == 0U);

    fake = BasePort(&metadata);
    AddDescriptors(&fake, &metadata.confirmed_image, NULL, true);
    fake.initial_msp = BOOT_SRAM_BASE_ADDRESS + 4U;
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(20U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_VECTOR_INVALID);
    EXPECT(fake.jump_calls == 0U);

    fake = BasePort(&metadata);
    AddDescriptors(&fake, &metadata.confirmed_image, NULL, true);
    fake.jump_succeeds = false;
    port = Bind(&fake);
    EXPECT(BootloaderExecutor_Init(&port));
    EXPECT(Run(20U).last_result ==
           BOOTLOADER_EXECUTOR_RESULT_JUMP_REJECTED);
    EXPECT(fake.jump_calls == 1U);
    return true;
}

int main(void)
{
    if (!TestConfirmedBoot() ||
        !TestCompleteInstallAndTrialAttemptOne() ||
        !TestResumeInstalling() ||
        !TestTrialLimitRollback() ||
        !TestFailClosedDependencies())
    {
        return 1;
    }
    (void)printf("PASS bootloader_executor assertions=%lu\n",
                 (unsigned long)assertion_count);
    return 0;
}
