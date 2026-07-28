#include "firmware_update_coordinator.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t assertion_count;
static bool authorization_granted;
static uint32_t authorization_call_count;
static bool snapshot_available;
static bool prepare_accepted;
static bool write_accepted;
static bool finalize_accepted;
static StagedImageResult finalize_failure_result;
static bool abort_accepted;
static bool abort_completes_immediately;
static uint32_t prepare_call_count;
static uint32_t write_call_count;
static uint32_t finalize_call_count;
static uint32_t abort_call_count;
static uint32_t captured_offset;
static size_t captured_length;
static uint8_t captured_data[256];
static StagedImageSlot captured_slot;
static StagedImageManifest captured_manifest;
static StagedImageStorageSnapshot fake_staged_snapshot;

#define HOST_EXPECT(condition)                                            \
    do                                                                    \
    {                                                                     \
        assertion_count++;                                                \
        if (!(condition))                                                 \
        {                                                                 \
            (void)fprintf(                                                \
                stderr,                                                   \
                "FAIL %s:%d: %s\n",                                     \
                __FILE__,                                                 \
                __LINE__,                                                 \
                #condition                                                \
            );                                                            \
            exit(EXIT_FAILURE);                                           \
        }                                                                 \
    } while (0)

static bool Host_Authorization(void *context)
{
    HOST_EXPECT(context == (void *)&authorization_granted);
    authorization_call_count++;
    return authorization_granted;
}

bool StagedImageStorage_GetSnapshot(
    StagedImageStorageSnapshot *snapshot
)
{
    if (!snapshot_available || (snapshot == NULL))
    {
        return false;
    }

    *snapshot = fake_staged_snapshot;
    return true;
}

bool StagedImageStorage_StartPrepare(
    StagedImageSlot slot,
    const StagedImageManifest *manifest,
    uint32_t now_ms
)
{
    (void)now_ms;
    prepare_call_count++;
    captured_slot = slot;

    if (manifest != NULL)
    {
        captured_manifest = *manifest;
    }

    if (prepare_accepted)
    {
        fake_staged_snapshot.phase =
            STAGED_IMAGE_PHASE_PREPARE_ERASE;
        fake_staged_snapshot.last_result =
            STAGED_IMAGE_RESULT_IN_PROGRESS;
        fake_staged_snapshot.target_slot = slot;
        fake_staged_snapshot.expected_length = manifest->image_length;
        fake_staged_snapshot.received_length = 0U;
    }

    return prepare_accepted;
}

bool StagedImageStorage_StartWrite(
    uint32_t offset,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    (void)now_ms;
    write_call_count++;
    captured_offset = offset;
    captured_length = length;

    if ((data != NULL) && (length <= sizeof(captured_data)))
    {
        memcpy(captured_data, data, length);
    }

    if (write_accepted)
    {
        fake_staged_snapshot.phase =
            STAGED_IMAGE_PHASE_WRITE_DATA;
        fake_staged_snapshot.last_result =
            STAGED_IMAGE_RESULT_IN_PROGRESS;
    }

    return write_accepted;
}

bool StagedImageStorage_StartFinalize(uint32_t now_ms)
{
    (void)now_ms;
    finalize_call_count++;

    if (finalize_accepted)
    {
        fake_staged_snapshot.phase =
            STAGED_IMAGE_PHASE_FINALIZE_BODY;
        fake_staged_snapshot.last_result =
            STAGED_IMAGE_RESULT_IN_PROGRESS;
    }
    else if (finalize_failure_result != STAGED_IMAGE_RESULT_NONE)
    {
        fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_FAILED;
        fake_staged_snapshot.last_result = finalize_failure_result;
    }

    return finalize_accepted;
}

bool StagedImageStorage_RequestAbort(void)
{
    abort_call_count++;

    if (abort_accepted && abort_completes_immediately)
    {
        fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
        fake_staged_snapshot.last_result =
            STAGED_IMAGE_RESULT_ABORTED;
        fake_staged_snapshot.expected_length = 0U;
        fake_staged_snapshot.received_length = 0U;
    }

    return abort_accepted;
}

static StagedImageManifest Host_MakeManifest(void)
{
    StagedImageManifest manifest;

    memset(&manifest, 0, sizeof(manifest));
    manifest.signature_algorithm = 1U;
    manifest.signing_key_id = 1U;
    manifest.firmware_version = 0x00010002UL;
    manifest.target_id = 0x46443436UL;
    manifest.image_length = 256U;
    manifest.image_crc32 = 0x12345678UL;
    memset(manifest.image_sha256, 0xA5,
           sizeof(manifest.image_sha256));
    memset(manifest.signature, 0x5A,
           sizeof(manifest.signature));
    return manifest;
}

static FirmwareUpdateCoordinatorConfiguration Host_MakeConfiguration(
    uint32_t timeout_ms
)
{
    FirmwareUpdateCoordinatorConfiguration configuration =
    {
        .authorization_function = Host_Authorization,
        .authorization_context = &authorization_granted,
        .inactivity_timeout_ms = timeout_ms
    };
    return configuration;
}

static void Host_ResetFakes(void)
{
    authorization_granted = true;
    authorization_call_count = 0U;
    snapshot_available = true;
    prepare_accepted = true;
    write_accepted = true;
    finalize_accepted = true;
    finalize_failure_result = STAGED_IMAGE_RESULT_NONE;
    abort_accepted = true;
    abort_completes_immediately = true;
    prepare_call_count = 0U;
    write_call_count = 0U;
    finalize_call_count = 0U;
    abort_call_count = 0U;
    captured_offset = 0U;
    captured_length = 0U;
    captured_slot = STAGED_IMAGE_SLOT_NONE;
    memset(captured_data, 0, sizeof(captured_data));
    memset(&captured_manifest, 0, sizeof(captured_manifest));
    memset(&fake_staged_snapshot, 0, sizeof(fake_staged_snapshot));
    fake_staged_snapshot.initialized = true;
    fake_staged_snapshot.ready = true;
    fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
    fake_staged_snapshot.last_result = STAGED_IMAGE_RESULT_SUCCESS;
    fake_staged_snapshot.target_slot = STAGED_IMAGE_SLOT_NONE;
}

static FirmwareUpdateCoordinatorSnapshot Host_GetSnapshot(void)
{
    FirmwareUpdateCoordinatorSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    HOST_EXPECT(FirmwareUpdateCoordinator_GetSnapshot(&snapshot));
    return snapshot;
}

static uint8_t Host_OpenSession(
    uint8_t client_id,
    uint32_t now_ms,
    const StagedImageManifest *manifest
)
{
    uint8_t token = 0U;
    HOST_EXPECT(FirmwareUpdateCoordinator_Open(
        client_id,
        STAGED_IMAGE_SLOT_A,
        manifest,
        now_ms,
        &token
    ));
    HOST_EXPECT(token != 0U);
    return token;
}

static void Host_MakeReadyForData(void)
{
    fake_staged_snapshot.phase =
        STAGED_IMAGE_PHASE_READY_FOR_DATA;
    fake_staged_snapshot.last_result =
        STAGED_IMAGE_RESULT_SUCCESS;
    FirmwareUpdateCoordinator_Process(100U);
    HOST_EXPECT(Host_GetSnapshot().state ==
                FIRMWARE_UPDATE_STATE_READY_FOR_DATA);
}

static void TestInitializationAndReadOnlySnapshot(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    FirmwareUpdateCoordinatorSnapshot snapshot;

    Host_ResetFakes();
    HOST_EXPECT(!FirmwareUpdateCoordinator_Init(NULL));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(!snapshot.initialized);
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_DISABLED);
    HOST_EXPECT(snapshot.last_result ==
                FIRMWARE_UPDATE_RESULT_INVALID_CONFIGURATION);

    configuration = Host_MakeConfiguration(999U);
    HOST_EXPECT(!FirmwareUpdateCoordinator_Init(&configuration));
    configuration = Host_MakeConfiguration(60001U);
    HOST_EXPECT(!FirmwareUpdateCoordinator_Init(&configuration));
    configuration = Host_MakeConfiguration(5000U);
    configuration.authorization_function = NULL;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Init(&configuration));

    configuration = Host_MakeConfiguration(5000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.authorized_now);
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_IDLE);
    HOST_EXPECT(snapshot.inactivity_timeout_ms == 5000U);
    HOST_EXPECT(snapshot.initialization_attempts == 4U);
    HOST_EXPECT(prepare_call_count == 0U);
    HOST_EXPECT(write_call_count == 0U);
    HOST_EXPECT(finalize_call_count == 0U);
    HOST_EXPECT(abort_call_count == 0U);

    const uint32_t calls_before_snapshot = authorization_call_count;
    HOST_EXPECT(FirmwareUpdateCoordinator_GetSnapshot(&snapshot));
    HOST_EXPECT(authorization_call_count == calls_before_snapshot);
    HOST_EXPECT(!FirmwareUpdateCoordinator_GetSnapshot(NULL));

    fake_staged_snapshot.ready = false;
    FirmwareUpdateCoordinator_Process(1U);
    HOST_EXPECT(!FirmwareUpdateCoordinator_IsReady());
}

static void TestOpenValidationAndAuthorization(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    StagedImageManifest manifest = Host_MakeManifest();
    FirmwareUpdateCoordinatorSnapshot snapshot;
    uint8_t token = 0xA5U;

    Host_ResetFakes();
    configuration = Host_MakeConfiguration(5000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));

    authorization_granted = false;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_A, &manifest, 0U, &token));
    HOST_EXPECT(token == 0U);
    HOST_EXPECT(prepare_call_count == 0U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.last_result ==
                FIRMWARE_UPDATE_RESULT_UNAUTHORIZED);
    HOST_EXPECT(snapshot.unauthorized_rejections == 1U);

    authorization_granted = true;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        0U, STAGED_IMAGE_SLOT_A, &manifest, 0U, &token));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_NONE, &manifest, 0U, &token));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_A, NULL, 0U, &token));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_A, &manifest, 0U, NULL));
    HOST_EXPECT(prepare_call_count == 0U);

    fake_staged_snapshot.ready = false;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_A, &manifest, 0U, &token));
    HOST_EXPECT(Host_GetSnapshot().last_result ==
                FIRMWARE_UPDATE_RESULT_NOT_READY);

    fake_staged_snapshot.ready = true;
    fake_staged_snapshot.recovery_conflict = true;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_A, &manifest, 0U, &token));
    HOST_EXPECT(Host_GetSnapshot().last_result ==
                FIRMWARE_UPDATE_RESULT_RECOVERY_CONFLICT);

    fake_staged_snapshot.recovery_conflict = false;
    fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_READY_FOR_DATA;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_A, &manifest, 0U, &token));
    HOST_EXPECT(Host_GetSnapshot().last_result ==
                FIRMWARE_UPDATE_RESULT_BUSY);

    fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
    prepare_accepted = false;
    fake_staged_snapshot.last_result =
        STAGED_IMAGE_RESULT_PRESERVE_NEWEST;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        1U, STAGED_IMAGE_SLOT_A, &manifest, 0U, &token));
    HOST_EXPECT(Host_GetSnapshot().last_result ==
                FIRMWARE_UPDATE_RESULT_BUSY);
}

static void TestOpenOwnershipAndWriteLifecycle(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    StagedImageManifest manifest = Host_MakeManifest();
    FirmwareUpdateCoordinatorSnapshot snapshot;
    uint8_t data[16];
    uint8_t other_token = 0U;

    memset(data, 0x3C, sizeof(data));
    Host_ResetFakes();
    configuration = Host_MakeConfiguration(5000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));
    const uint8_t token = Host_OpenSession(7U, 10U, &manifest);

    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.session_active);
    HOST_EXPECT(snapshot.client_id == 7U);
    HOST_EXPECT(snapshot.session_token == token);
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_PREPARING);
    HOST_EXPECT(snapshot.target_slot == STAGED_IMAGE_SLOT_A);
    HOST_EXPECT(snapshot.expected_length == manifest.image_length);
    HOST_EXPECT(snapshot.accepted_opens == 1U);
    HOST_EXPECT(prepare_call_count == 1U);
    HOST_EXPECT(captured_slot == STAGED_IMAGE_SLOT_A);
    HOST_EXPECT(memcmp(&captured_manifest, &manifest,
                       sizeof(manifest)) == 0);

    HOST_EXPECT(!FirmwareUpdateCoordinator_Open(
        8U, STAGED_IMAGE_SLOT_B, &manifest, 11U, &other_token));
    HOST_EXPECT(other_token == 0U);
    HOST_EXPECT(prepare_call_count == 1U);

    HOST_EXPECT(!FirmwareUpdateCoordinator_KeepAlive(8U, token, 12U));
    HOST_EXPECT(!FirmwareUpdateCoordinator_KeepAlive(7U,
                                                      (uint8_t)(token + 1U),
                                                      12U));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Write(
        8U, token, 0U, data, sizeof(data), 12U));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Finalize(8U, token, 12U));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Abort(8U, token));
    HOST_EXPECT(write_call_count == 0U);
    HOST_EXPECT(finalize_call_count == 0U);
    HOST_EXPECT(abort_call_count == 0U);

    Host_MakeReadyForData();
    snapshot = Host_GetSnapshot();
    const uint32_t prior_activity = snapshot.last_activity_ms;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Write(
        7U, token, 0U, NULL, sizeof(data), 20U));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Write(
        7U, token, 0U, data, 0U, 20U));
    HOST_EXPECT(!FirmwareUpdateCoordinator_Write(
        7U, token, 0U, data, 257U, 20U));
    HOST_EXPECT(Host_GetSnapshot().last_activity_ms == prior_activity);
    HOST_EXPECT(write_call_count == 0U);

    write_accepted = false;
    fake_staged_snapshot.last_result =
        STAGED_IMAGE_RESULT_OUT_OF_ORDER;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Write(
        7U, token, 4U, data, sizeof(data), 21U));
    HOST_EXPECT(Host_GetSnapshot().last_result ==
                FIRMWARE_UPDATE_RESULT_OUT_OF_ORDER);
    HOST_EXPECT(Host_GetSnapshot().last_activity_ms == prior_activity);

    write_accepted = true;
    fake_staged_snapshot.last_result = STAGED_IMAGE_RESULT_SUCCESS;
    HOST_EXPECT(FirmwareUpdateCoordinator_Write(
        7U, token, 0U, data, sizeof(data), 22U));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_WRITING);
    HOST_EXPECT(snapshot.last_activity_ms == 22U);
    HOST_EXPECT(captured_offset == 0U);
    HOST_EXPECT(captured_length == sizeof(data));
    HOST_EXPECT(memcmp(captured_data, data, sizeof(data)) == 0);

    HOST_EXPECT(!FirmwareUpdateCoordinator_Write(
        7U, token, 16U, data, sizeof(data), 23U));
    HOST_EXPECT(Host_GetSnapshot().last_activity_ms == 22U);

    fake_staged_snapshot.received_length = 16U;
    fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_READY_FOR_DATA;
    fake_staged_snapshot.last_result = STAGED_IMAGE_RESULT_SUCCESS;
    FirmwareUpdateCoordinator_Process(24U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state ==
                FIRMWARE_UPDATE_STATE_READY_FOR_DATA);
    HOST_EXPECT(snapshot.received_length == 16U);

    HOST_EXPECT(FirmwareUpdateCoordinator_KeepAlive(7U, token, 30U));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.last_activity_ms == 30U);
    HOST_EXPECT(snapshot.accepted_keepalives == 1U);
}

static void TestFinalizeAndCommitBoundary(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    StagedImageManifest manifest = Host_MakeManifest();
    FirmwareUpdateCoordinatorSnapshot snapshot;

    Host_ResetFakes();
    configuration = Host_MakeConfiguration(1000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));
    const uint8_t token = Host_OpenSession(2U, 100U, &manifest);
    Host_MakeReadyForData();

    fake_staged_snapshot.received_length = 128U;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Finalize(
        2U, token, 150U));
    HOST_EXPECT(Host_GetSnapshot().last_result ==
                FIRMWARE_UPDATE_RESULT_OUT_OF_ORDER);
    HOST_EXPECT(finalize_call_count == 0U);

    fake_staged_snapshot.received_length = manifest.image_length;
    HOST_EXPECT(FirmwareUpdateCoordinator_Finalize(
        2U, token, 160U));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_FINALIZING);
    HOST_EXPECT(snapshot.session_active);
    HOST_EXPECT(finalize_call_count == 1U);
    HOST_EXPECT(!FirmwareUpdateCoordinator_Abort(2U, token));
    HOST_EXPECT(abort_call_count == 0U);

    authorization_granted = false;
    FirmwareUpdateCoordinator_Process(5000U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_FINALIZING);
    HOST_EXPECT(snapshot.session_active);
    HOST_EXPECT(abort_call_count == 0U);

    fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
    fake_staged_snapshot.last_result = STAGED_IMAGE_RESULT_SUCCESS;
    FirmwareUpdateCoordinator_Process(5001U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_COMPLETE);
    HOST_EXPECT(snapshot.last_result == FIRMWARE_UPDATE_RESULT_SUCCESS);
    HOST_EXPECT(!snapshot.session_active);
    HOST_EXPECT(snapshot.client_id == 0U);
    HOST_EXPECT(snapshot.session_token == 0U);
    HOST_EXPECT(snapshot.completed_sessions == 1U);

    authorization_granted = true;
    const uint8_t next_token = Host_OpenSession(3U, 6000U, &manifest);
    HOST_EXPECT(next_token != token);
}

static void TestSynchronousFinalizeFailure(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    StagedImageManifest manifest = Host_MakeManifest();
    FirmwareUpdateCoordinatorSnapshot snapshot;

    Host_ResetFakes();
    configuration = Host_MakeConfiguration(5000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));
    const uint8_t token = Host_OpenSession(5U, 0U, &manifest);
    Host_MakeReadyForData();
    fake_staged_snapshot.received_length = manifest.image_length;
    finalize_accepted = false;
    finalize_failure_result =
        STAGED_IMAGE_RESULT_CRC_MISMATCH;

    HOST_EXPECT(!FirmwareUpdateCoordinator_Finalize(
        5U, token, 1U));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_FAILED);
    HOST_EXPECT(snapshot.last_result ==
                FIRMWARE_UPDATE_RESULT_CRC_MISMATCH);
    HOST_EXPECT(!snapshot.session_active);
    HOST_EXPECT(snapshot.storage_failure_count == 1U);
}

static void TestAbortTimeoutAndAuthorizationLoss(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    StagedImageManifest manifest = Host_MakeManifest();
    FirmwareUpdateCoordinatorSnapshot snapshot;

    Host_ResetFakes();
    configuration = Host_MakeConfiguration(1000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));
    uint8_t token = Host_OpenSession(1U, 100U, &manifest);
    HOST_EXPECT(FirmwareUpdateCoordinator_Abort(1U, token));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(!snapshot.session_active);
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_ABORTING);
    HOST_EXPECT(snapshot.last_result == FIRMWARE_UPDATE_RESULT_ABORTED);
    HOST_EXPECT(abort_call_count == 1U);
    FirmwareUpdateCoordinator_Process(101U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_IDLE);
    HOST_EXPECT(snapshot.target_slot == STAGED_IMAGE_SLOT_NONE);
    HOST_EXPECT(snapshot.last_result == FIRMWARE_UPDATE_RESULT_ABORTED);

    token = Host_OpenSession(1U, UINT32_MAX - 500U, &manifest);
    FirmwareUpdateCoordinator_Process(200U);
    HOST_EXPECT(Host_GetSnapshot().session_active);
    FirmwareUpdateCoordinator_Process(500U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(!snapshot.session_active);
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_ABORTING);
    HOST_EXPECT(snapshot.last_result == FIRMWARE_UPDATE_RESULT_TIMEOUT);
    HOST_EXPECT(snapshot.timeout_count == 1U);
    HOST_EXPECT(abort_call_count == 2U);
    FirmwareUpdateCoordinator_Process(501U);
    HOST_EXPECT(Host_GetSnapshot().state == FIRMWARE_UPDATE_STATE_IDLE);

    token = Host_OpenSession(1U, 1000U, &manifest);
    authorization_granted = false;
    FirmwareUpdateCoordinator_Process(1001U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(!snapshot.session_active);
    HOST_EXPECT(snapshot.last_result ==
                FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST);
    HOST_EXPECT(snapshot.authorization_loss_count == 1U);
    HOST_EXPECT(abort_call_count == 3U);
    FirmwareUpdateCoordinator_Process(1002U);
    HOST_EXPECT(Host_GetSnapshot().state == FIRMWARE_UPDATE_STATE_IDLE);

    authorization_granted = true;
    token = Host_OpenSession(1U, 2000U, &manifest);
    authorization_granted = false;
    HOST_EXPECT(!FirmwareUpdateCoordinator_KeepAlive(
        1U, token, 2001U));
    HOST_EXPECT(Host_GetSnapshot().last_result ==
                FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST);
    HOST_EXPECT(abort_call_count == 4U);
}

static void TestStorageFailureAndInternalFailure(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    StagedImageManifest manifest = Host_MakeManifest();
    FirmwareUpdateCoordinatorSnapshot snapshot;

    Host_ResetFakes();
    configuration = Host_MakeConfiguration(5000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));
    (void)Host_OpenSession(1U, 0U, &manifest);
    fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_FAILED;
    fake_staged_snapshot.last_result =
        STAGED_IMAGE_RESULT_MEDIA_FAILURE;
    FirmwareUpdateCoordinator_Process(1U);
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_FAILED);
    HOST_EXPECT(snapshot.last_result ==
                FIRMWARE_UPDATE_RESULT_MEDIA_FAILURE);
    HOST_EXPECT(!snapshot.session_active);
    HOST_EXPECT(snapshot.storage_failure_count == 1U);

    fake_staged_snapshot.phase = STAGED_IMAGE_PHASE_IDLE;
    fake_staged_snapshot.last_result = STAGED_IMAGE_RESULT_SUCCESS;
    const uint8_t token = Host_OpenSession(2U, 2U, &manifest);
    abort_accepted = false;
    HOST_EXPECT(!FirmwareUpdateCoordinator_Abort(2U, token));
    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.state == FIRMWARE_UPDATE_STATE_FAILED);
    HOST_EXPECT(snapshot.last_result ==
                FIRMWARE_UPDATE_RESULT_INTERNAL_ERROR);
    HOST_EXPECT(!snapshot.session_active);
    HOST_EXPECT(snapshot.internal_error_count == 1U);

    snapshot_available = false;
    FirmwareUpdateCoordinator_Process(3U);
    HOST_EXPECT(!FirmwareUpdateCoordinator_IsReady());
}

static void TestTokenWrapCountersAndStrings(void)
{
    FirmwareUpdateCoordinatorConfiguration configuration;
    StagedImageManifest manifest = Host_MakeManifest();
    FirmwareUpdateCoordinatorSnapshot snapshot;

    Host_ResetFakes();
    configuration = Host_MakeConfiguration(5000U);
    HOST_EXPECT(FirmwareUpdateCoordinator_Init(&configuration));

    for (uint32_t cycle = 0U; cycle < 260U; cycle++)
    {
        const uint8_t token = Host_OpenSession(1U, cycle, &manifest);
        HOST_EXPECT(token != 0U);
        HOST_EXPECT(FirmwareUpdateCoordinator_Abort(1U, token));
        FirmwareUpdateCoordinator_Process(cycle);
        HOST_EXPECT(Host_GetSnapshot().state ==
                    FIRMWARE_UPDATE_STATE_IDLE);
    }

    snapshot = Host_GetSnapshot();
    HOST_EXPECT(snapshot.open_requests == 4U);
    HOST_EXPECT(snapshot.accepted_opens == 4U);
    HOST_EXPECT(snapshot.abort_requests == 4U);
    HOST_EXPECT(snapshot.accepted_aborts == 4U);

    HOST_EXPECT(strcmp(FirmwareUpdateCoordinator_StateToString(
                           FIRMWARE_UPDATE_STATE_DISABLED),
                       "DISABLED") == 0);
    HOST_EXPECT(strcmp(FirmwareUpdateCoordinator_StateToString(
                           FIRMWARE_UPDATE_STATE_FINALIZING),
                       "FINALIZING") == 0);
    HOST_EXPECT(strcmp(FirmwareUpdateCoordinator_StateToString(
                           (FirmwareUpdateState)0x7F),
                       "UNKNOWN") == 0);
    HOST_EXPECT(strcmp(FirmwareUpdateCoordinator_ResultToString(
                           FIRMWARE_UPDATE_RESULT_TIMEOUT),
                       "TIMEOUT") == 0);
    HOST_EXPECT(strcmp(FirmwareUpdateCoordinator_ResultToString(
                           FIRMWARE_UPDATE_RESULT_RECOVERY_CONFLICT),
                       "RECOVERY_CONFLICT") == 0);
    HOST_EXPECT(strcmp(FirmwareUpdateCoordinator_ResultToString(
                           (FirmwareUpdateResult)0x7F),
                       "UNKNOWN") == 0);
}

int main(void)
{
    TestInitializationAndReadOnlySnapshot();
    TestOpenValidationAndAuthorization();
    TestOpenOwnershipAndWriteLifecycle();
    TestFinalizeAndCommitBoundary();
    TestSynchronousFinalizeFailure();
    TestAbortTimeoutAndAuthorizationLoss();
    TestStorageFailureAndInternalFailure();
    TestTokenWrapCountersAndStrings();

    (void)printf(
        "Firmware update coordinator host tests: PASS assertions=%lu\n",
        (unsigned long)assertion_count
    );
    return EXIT_SUCCESS;
}
