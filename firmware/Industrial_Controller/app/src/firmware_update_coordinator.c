/**
 * @file firmware_update_coordinator.c
 * @brief Implements authorized staged firmware-update session ownership.
 */

#include "firmware_update_coordinator.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifndef FIRMWARE_UPDATE_COUNTER_MAX
#define FIRMWARE_UPDATE_COUNTER_MAX UINT32_MAX
#endif

_Static_assert(
    FIRMWARE_UPDATE_COUNTER_MAX <= UINT32_MAX,
    "Firmware update counter limit exceeds uint32_t"
);

static FirmwareUpdateCoordinatorConfiguration coordinator_configuration;
static FirmwareUpdateCoordinatorSnapshot coordinator_snapshot;
static uint8_t next_session_token = 1U;

static void FirmwareUpdateCoordinator_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < FIRMWARE_UPDATE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void FirmwareUpdateCoordinator_ClearOwnership(void)
{
    coordinator_snapshot.session_active = false;
    coordinator_snapshot.client_id = 0U;
    coordinator_snapshot.session_token = 0U;
}

static uint8_t FirmwareUpdateCoordinator_AllocateToken(void)
{
    const uint8_t allocated_token = next_session_token;

    next_session_token++;
    if (next_session_token == 0U)
    {
        next_session_token = 1U;
    }

    return allocated_token;
}

static bool FirmwareUpdateCoordinator_ReadAuthorization(void)
{
    if (coordinator_configuration.authorization_function == NULL)
    {
        return false;
    }

    return coordinator_configuration.authorization_function(
        coordinator_configuration.authorization_context
    );
}

static FirmwareUpdateResult FirmwareUpdateCoordinator_MapStagedResult(
    StagedImageResult result
)
{
    switch (result)
    {
        case STAGED_IMAGE_RESULT_SUCCESS:
            return FIRMWARE_UPDATE_RESULT_SUCCESS;

        case STAGED_IMAGE_RESULT_IN_PROGRESS:
            return FIRMWARE_UPDATE_RESULT_IN_PROGRESS;

        case STAGED_IMAGE_RESULT_INVALID_ARGUMENT:
            return FIRMWARE_UPDATE_RESULT_INVALID_ARGUMENT;

        case STAGED_IMAGE_RESULT_NOT_READY:
            return FIRMWARE_UPDATE_RESULT_NOT_READY;

        case STAGED_IMAGE_RESULT_BUSY:
        case STAGED_IMAGE_RESULT_PRESERVE_NEWEST:
            return FIRMWARE_UPDATE_RESULT_BUSY;

        case STAGED_IMAGE_RESULT_OUT_OF_ORDER:
            return FIRMWARE_UPDATE_RESULT_OUT_OF_ORDER;

        case STAGED_IMAGE_RESULT_CRC_MISMATCH:
            return FIRMWARE_UPDATE_RESULT_CRC_MISMATCH;

        case STAGED_IMAGE_RESULT_ABORTED:
            return FIRMWARE_UPDATE_RESULT_ABORTED;

        case STAGED_IMAGE_RESULT_MEDIA_FAILURE:
            return FIRMWARE_UPDATE_RESULT_MEDIA_FAILURE;

        case STAGED_IMAGE_RESULT_RECOVERY_CONFLICT:
            return FIRMWARE_UPDATE_RESULT_RECOVERY_CONFLICT;

        case STAGED_IMAGE_RESULT_NONE:
        default:
            return FIRMWARE_UPDATE_RESULT_INTERNAL_ERROR;
    }
}

static bool FirmwareUpdateCoordinator_ReadStagedSnapshot(
    StagedImageStorageSnapshot *staged_snapshot
)
{
    if ((staged_snapshot == NULL) ||
        !StagedImageStorage_GetSnapshot(staged_snapshot))
    {
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.internal_error_count
        );
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_INTERNAL_ERROR;
        coordinator_snapshot.ready = false;
        return false;
    }

    coordinator_snapshot.ready =
        coordinator_snapshot.initialized &&
        staged_snapshot->ready &&
        !staged_snapshot->recovery_conflict;
    coordinator_snapshot.staged_phase = staged_snapshot->phase;
    coordinator_snapshot.staged_result =
        staged_snapshot->last_result;
    coordinator_snapshot.expected_length =
        staged_snapshot->expected_length;
    coordinator_snapshot.received_length =
        staged_snapshot->received_length;
    return true;
}

static void FirmwareUpdateCoordinator_FailFromStorage(
    StagedImageResult staged_result
)
{
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_FAILED;
    coordinator_snapshot.last_result =
        FirmwareUpdateCoordinator_MapStagedResult(staged_result);
    FirmwareUpdateCoordinator_ClearOwnership();
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.storage_failure_count
    );
}

static void FirmwareUpdateCoordinator_BeginAbort(
    FirmwareUpdateResult reason
)
{
    const bool abort_accepted =
        StagedImageStorage_RequestAbort();

    FirmwareUpdateCoordinator_ClearOwnership();
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_ABORTING;
    coordinator_snapshot.last_result = reason;

    if (!abort_accepted)
    {
        coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_FAILED;
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_INTERNAL_ERROR;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.internal_error_count
        );
    }
}

static bool FirmwareUpdateCoordinator_OwnerMatches(
    uint8_t client_id,
    uint8_t session_token
)
{
    return coordinator_snapshot.session_active &&
           (client_id != 0U) &&
           (session_token != 0U) &&
           (coordinator_snapshot.client_id == client_id) &&
           (coordinator_snapshot.session_token == session_token);
}

static bool FirmwareUpdateCoordinator_ValidateActiveOwner(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t now_ms
)
{
    if (!FirmwareUpdateCoordinator_OwnerMatches(
            client_id,
            session_token))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_INVALID_SESSION;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.invalid_session_rejections
        );
        return false;
    }

    if (coordinator_snapshot.state ==
        FIRMWARE_UPDATE_STATE_FINALIZING)
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_BUSY;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.busy_rejections
        );
        return false;
    }

    coordinator_snapshot.authorized_now =
        FirmwareUpdateCoordinator_ReadAuthorization();
    if (!coordinator_snapshot.authorized_now)
    {
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.authorization_loss_count
        );
        FirmwareUpdateCoordinator_BeginAbort(
            FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST
        );
        return false;
    }

    if ((uint32_t)(now_ms -
                   coordinator_snapshot.last_activity_ms) >=
        coordinator_snapshot.inactivity_timeout_ms)
    {
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.timeout_count
        );
        FirmwareUpdateCoordinator_BeginAbort(
            FIRMWARE_UPDATE_RESULT_TIMEOUT
        );
        return false;
    }

    return true;
}

bool FirmwareUpdateCoordinator_Init(
    const FirmwareUpdateCoordinatorConfiguration *configuration
)
{
    const uint32_t prior_initialization_attempts =
        coordinator_snapshot.initialization_attempts;
    StagedImageStorageSnapshot staged_snapshot = {0};

    memset(&coordinator_configuration, 0,
           sizeof(coordinator_configuration));
    memset(&coordinator_snapshot, 0,
           sizeof(coordinator_snapshot));

    coordinator_snapshot.initialization_attempts =
        prior_initialization_attempts;
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.initialization_attempts
    );
    coordinator_snapshot.state =
        FIRMWARE_UPDATE_STATE_DISABLED;
    coordinator_snapshot.target_slot = STAGED_IMAGE_SLOT_NONE;

    if ((configuration == NULL) ||
        (configuration->authorization_function == NULL) ||
        (configuration->inactivity_timeout_ms <
         FIRMWARE_UPDATE_MIN_TIMEOUT_MS) ||
        (configuration->inactivity_timeout_ms >
         FIRMWARE_UPDATE_MAX_TIMEOUT_MS))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_INVALID_CONFIGURATION;
        return false;
    }

    coordinator_configuration = *configuration;
    coordinator_snapshot.initialized = true;
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_IDLE;
    coordinator_snapshot.last_result =
        FIRMWARE_UPDATE_RESULT_SUCCESS;
    coordinator_snapshot.inactivity_timeout_ms =
        configuration->inactivity_timeout_ms;
    coordinator_snapshot.authorized_now =
        FirmwareUpdateCoordinator_ReadAuthorization();
    next_session_token = 1U;

    (void)FirmwareUpdateCoordinator_ReadStagedSnapshot(
        &staged_snapshot
    );
    return true;
}

bool FirmwareUpdateCoordinator_Open(
    uint8_t client_id,
    StagedImageSlot slot,
    const StagedImageManifest *manifest,
    uint32_t now_ms,
    uint8_t *session_token
)
{
    StagedImageStorageSnapshot staged_snapshot = {0};

    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.open_requests
    );

    if (session_token != NULL)
    {
        *session_token = 0U;
    }

    if (!coordinator_snapshot.initialized)
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_NOT_READY;
        return false;
    }

    if ((client_id == 0U) ||
        ((slot != STAGED_IMAGE_SLOT_A) &&
         (slot != STAGED_IMAGE_SLOT_B)) ||
        (manifest == NULL) ||
        (session_token == NULL))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_INVALID_ARGUMENT;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.invalid_argument_rejections
        );
        return false;
    }

    if (coordinator_snapshot.session_active ||
        (coordinator_snapshot.state ==
         FIRMWARE_UPDATE_STATE_ABORTING) ||
        (coordinator_snapshot.state ==
         FIRMWARE_UPDATE_STATE_PREPARING) ||
        (coordinator_snapshot.state ==
         FIRMWARE_UPDATE_STATE_WRITING) ||
        (coordinator_snapshot.state ==
         FIRMWARE_UPDATE_STATE_FINALIZING))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_BUSY;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.busy_rejections
        );
        return false;
    }

    coordinator_snapshot.authorized_now =
        FirmwareUpdateCoordinator_ReadAuthorization();
    if (!coordinator_snapshot.authorized_now)
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_UNAUTHORIZED;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.unauthorized_rejections
        );
        return false;
    }

    if (!FirmwareUpdateCoordinator_ReadStagedSnapshot(
            &staged_snapshot) ||
        !coordinator_snapshot.ready)
    {
        coordinator_snapshot.last_result =
            staged_snapshot.recovery_conflict ?
                FIRMWARE_UPDATE_RESULT_RECOVERY_CONFLICT :
                FIRMWARE_UPDATE_RESULT_NOT_READY;
        return false;
    }

    if (staged_snapshot.phase != STAGED_IMAGE_PHASE_IDLE)
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_BUSY;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.busy_rejections
        );
        return false;
    }

    if (!StagedImageStorage_StartPrepare(
            slot,
            manifest,
            now_ms))
    {
        (void)FirmwareUpdateCoordinator_ReadStagedSnapshot(
            &staged_snapshot
        );
        coordinator_snapshot.last_result =
            FirmwareUpdateCoordinator_MapStagedResult(
                staged_snapshot.last_result
            );
        return false;
    }

    coordinator_snapshot.session_active = true;
    coordinator_snapshot.client_id = client_id;
    coordinator_snapshot.session_token =
        FirmwareUpdateCoordinator_AllocateToken();
    coordinator_snapshot.target_slot = slot;
    coordinator_snapshot.last_activity_ms = now_ms;
    coordinator_snapshot.state =
        FIRMWARE_UPDATE_STATE_PREPARING;
    coordinator_snapshot.last_result =
        FIRMWARE_UPDATE_RESULT_IN_PROGRESS;
    coordinator_snapshot.expected_length = manifest->image_length;
    coordinator_snapshot.received_length = 0U;
    *session_token = coordinator_snapshot.session_token;
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.accepted_opens
    );
    return true;
}

bool FirmwareUpdateCoordinator_KeepAlive(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t now_ms
)
{
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.keepalive_requests
    );

    if (!FirmwareUpdateCoordinator_ValidateActiveOwner(
            client_id,
            session_token,
            now_ms))
    {
        return false;
    }

    coordinator_snapshot.last_activity_ms = now_ms;
    coordinator_snapshot.last_result =
        FIRMWARE_UPDATE_RESULT_SUCCESS;
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.accepted_keepalives
    );
    return true;
}

bool FirmwareUpdateCoordinator_Write(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t offset,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    StagedImageStorageSnapshot staged_snapshot;

    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.write_requests
    );

    if (!FirmwareUpdateCoordinator_ValidateActiveOwner(
            client_id,
            session_token,
            now_ms))
    {
        return false;
    }

    if ((data == NULL) ||
        (length == 0U) ||
        (length > 256U))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_INVALID_ARGUMENT;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.invalid_argument_rejections
        );
        return false;
    }

    if ((coordinator_snapshot.state !=
         FIRMWARE_UPDATE_STATE_READY_FOR_DATA) ||
        !FirmwareUpdateCoordinator_ReadStagedSnapshot(
            &staged_snapshot) ||
        (staged_snapshot.phase !=
         STAGED_IMAGE_PHASE_READY_FOR_DATA))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_BUSY;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.busy_rejections
        );
        return false;
    }

    if (!StagedImageStorage_StartWrite(
            offset,
            data,
            length,
            now_ms))
    {
        (void)FirmwareUpdateCoordinator_ReadStagedSnapshot(
            &staged_snapshot
        );
        coordinator_snapshot.last_result =
            FirmwareUpdateCoordinator_MapStagedResult(
                staged_snapshot.last_result
            );
        return false;
    }

    coordinator_snapshot.state =
        FIRMWARE_UPDATE_STATE_WRITING;
    coordinator_snapshot.last_result =
        FIRMWARE_UPDATE_RESULT_IN_PROGRESS;
    coordinator_snapshot.last_activity_ms = now_ms;
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.accepted_writes
    );
    return true;
}

bool FirmwareUpdateCoordinator_Finalize(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t now_ms
)
{
    StagedImageStorageSnapshot staged_snapshot;

    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.finalize_requests
    );

    if (!FirmwareUpdateCoordinator_ValidateActiveOwner(
            client_id,
            session_token,
            now_ms))
    {
        return false;
    }

    if ((coordinator_snapshot.state !=
         FIRMWARE_UPDATE_STATE_READY_FOR_DATA) ||
        !FirmwareUpdateCoordinator_ReadStagedSnapshot(
            &staged_snapshot) ||
        (staged_snapshot.phase !=
         STAGED_IMAGE_PHASE_READY_FOR_DATA))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_BUSY;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.busy_rejections
        );
        return false;
    }

    if (staged_snapshot.received_length !=
        staged_snapshot.expected_length)
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_OUT_OF_ORDER;
        return false;
    }

    if (!StagedImageStorage_StartFinalize(now_ms))
    {
        (void)FirmwareUpdateCoordinator_ReadStagedSnapshot(
            &staged_snapshot
        );
        if (staged_snapshot.phase == STAGED_IMAGE_PHASE_FAILED)
        {
            FirmwareUpdateCoordinator_FailFromStorage(
                staged_snapshot.last_result
            );
        }
        else
        {
            coordinator_snapshot.last_result =
                FirmwareUpdateCoordinator_MapStagedResult(
                    staged_snapshot.last_result
                );
        }
        return false;
    }

    coordinator_snapshot.state =
        FIRMWARE_UPDATE_STATE_FINALIZING;
    coordinator_snapshot.last_result =
        FIRMWARE_UPDATE_RESULT_IN_PROGRESS;
    coordinator_snapshot.last_activity_ms = now_ms;
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.accepted_finalizations
    );
    return true;
}

bool FirmwareUpdateCoordinator_Abort(
    uint8_t client_id,
    uint8_t session_token
)
{
    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.abort_requests
    );

    if (!FirmwareUpdateCoordinator_OwnerMatches(
            client_id,
            session_token))
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_INVALID_SESSION;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.invalid_session_rejections
        );
        return false;
    }

    if (coordinator_snapshot.state ==
        FIRMWARE_UPDATE_STATE_FINALIZING)
    {
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_BUSY;
        FirmwareUpdateCoordinator_Increment(
            &coordinator_snapshot.busy_rejections
        );
        return false;
    }

    FirmwareUpdateCoordinator_BeginAbort(
        FIRMWARE_UPDATE_RESULT_ABORTED
    );
    if (coordinator_snapshot.state ==
        FIRMWARE_UPDATE_STATE_FAILED)
    {
        return false;
    }

    FirmwareUpdateCoordinator_Increment(
        &coordinator_snapshot.accepted_aborts
    );
    return true;
}

void FirmwareUpdateCoordinator_Process(uint32_t now_ms)
{
    StagedImageStorageSnapshot staged_snapshot;

    if (!coordinator_snapshot.initialized)
    {
        return;
    }

    coordinator_snapshot.authorized_now =
        FirmwareUpdateCoordinator_ReadAuthorization();

    if (!FirmwareUpdateCoordinator_ReadStagedSnapshot(
            &staged_snapshot))
    {
        if (coordinator_snapshot.session_active)
        {
            FirmwareUpdateCoordinator_ClearOwnership();
            coordinator_snapshot.state =
                FIRMWARE_UPDATE_STATE_FAILED;
        }
        return;
    }

    if (coordinator_snapshot.session_active &&
        (coordinator_snapshot.state !=
         FIRMWARE_UPDATE_STATE_FINALIZING))
    {
        if (!coordinator_snapshot.authorized_now)
        {
            FirmwareUpdateCoordinator_Increment(
                &coordinator_snapshot.authorization_loss_count
            );
            FirmwareUpdateCoordinator_BeginAbort(
                FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST
            );
            return;
        }

        if ((uint32_t)(now_ms -
                       coordinator_snapshot.last_activity_ms) >=
            coordinator_snapshot.inactivity_timeout_ms)
        {
            FirmwareUpdateCoordinator_Increment(
                &coordinator_snapshot.timeout_count
            );
            FirmwareUpdateCoordinator_BeginAbort(
                FIRMWARE_UPDATE_RESULT_TIMEOUT
            );
            return;
        }
    }

    switch (coordinator_snapshot.state)
    {
        case FIRMWARE_UPDATE_STATE_PREPARING:
            if (staged_snapshot.phase ==
                STAGED_IMAGE_PHASE_READY_FOR_DATA)
            {
                coordinator_snapshot.state =
                    FIRMWARE_UPDATE_STATE_READY_FOR_DATA;
                coordinator_snapshot.last_result =
                    FIRMWARE_UPDATE_RESULT_SUCCESS;
            }
            else if (staged_snapshot.phase ==
                     STAGED_IMAGE_PHASE_FAILED)
            {
                FirmwareUpdateCoordinator_FailFromStorage(
                    staged_snapshot.last_result
                );
            }
            break;

        case FIRMWARE_UPDATE_STATE_WRITING:
            if (staged_snapshot.phase ==
                STAGED_IMAGE_PHASE_READY_FOR_DATA)
            {
                coordinator_snapshot.state =
                    FIRMWARE_UPDATE_STATE_READY_FOR_DATA;
                coordinator_snapshot.last_result =
                    FIRMWARE_UPDATE_RESULT_SUCCESS;
            }
            else if (staged_snapshot.phase ==
                     STAGED_IMAGE_PHASE_FAILED)
            {
                FirmwareUpdateCoordinator_FailFromStorage(
                    staged_snapshot.last_result
                );
            }
            break;

        case FIRMWARE_UPDATE_STATE_FINALIZING:
            if ((staged_snapshot.phase ==
                 STAGED_IMAGE_PHASE_IDLE) &&
                (staged_snapshot.last_result ==
                 STAGED_IMAGE_RESULT_SUCCESS))
            {
                coordinator_snapshot.state =
                    FIRMWARE_UPDATE_STATE_COMPLETE;
                coordinator_snapshot.last_result =
                    FIRMWARE_UPDATE_RESULT_SUCCESS;
                FirmwareUpdateCoordinator_ClearOwnership();
                FirmwareUpdateCoordinator_Increment(
                    &coordinator_snapshot.completed_sessions
                );
            }
            else if (staged_snapshot.phase ==
                     STAGED_IMAGE_PHASE_FAILED)
            {
                FirmwareUpdateCoordinator_FailFromStorage(
                    staged_snapshot.last_result
                );
            }
            break;

        case FIRMWARE_UPDATE_STATE_ABORTING:
            if ((staged_snapshot.phase ==
                 STAGED_IMAGE_PHASE_IDLE) &&
                (staged_snapshot.last_result ==
                 STAGED_IMAGE_RESULT_ABORTED))
            {
                coordinator_snapshot.state =
                    FIRMWARE_UPDATE_STATE_IDLE;
                coordinator_snapshot.target_slot =
                    STAGED_IMAGE_SLOT_NONE;
                coordinator_snapshot.expected_length = 0U;
                coordinator_snapshot.received_length = 0U;
            }
            else if (staged_snapshot.phase ==
                     STAGED_IMAGE_PHASE_FAILED)
            {
                FirmwareUpdateCoordinator_FailFromStorage(
                    staged_snapshot.last_result
                );
            }
            break;

        case FIRMWARE_UPDATE_STATE_READY_FOR_DATA:
            if (staged_snapshot.phase ==
                STAGED_IMAGE_PHASE_FAILED)
            {
                FirmwareUpdateCoordinator_FailFromStorage(
                    staged_snapshot.last_result
                );
            }
            break;

        case FIRMWARE_UPDATE_STATE_DISABLED:
        case FIRMWARE_UPDATE_STATE_IDLE:
        case FIRMWARE_UPDATE_STATE_COMPLETE:
        case FIRMWARE_UPDATE_STATE_FAILED:
        default:
            break;
    }
}

bool FirmwareUpdateCoordinator_IsReady(void)
{
    return coordinator_snapshot.ready;
}

bool FirmwareUpdateCoordinator_GetSnapshot(
    FirmwareUpdateCoordinatorSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = coordinator_snapshot;
    return true;
}

const char *FirmwareUpdateCoordinator_StateToString(
    FirmwareUpdateState state
)
{
    switch (state)
    {
        case FIRMWARE_UPDATE_STATE_DISABLED:
            return "DISABLED";
        case FIRMWARE_UPDATE_STATE_IDLE:
            return "IDLE";
        case FIRMWARE_UPDATE_STATE_PREPARING:
            return "PREPARING";
        case FIRMWARE_UPDATE_STATE_READY_FOR_DATA:
            return "READY_FOR_DATA";
        case FIRMWARE_UPDATE_STATE_WRITING:
            return "WRITING";
        case FIRMWARE_UPDATE_STATE_FINALIZING:
            return "FINALIZING";
        case FIRMWARE_UPDATE_STATE_ABORTING:
            return "ABORTING";
        case FIRMWARE_UPDATE_STATE_COMPLETE:
            return "COMPLETE";
        case FIRMWARE_UPDATE_STATE_FAILED:
            return "FAILED";
        default:
            return "UNKNOWN";
    }
}

const char *FirmwareUpdateCoordinator_ResultToString(
    FirmwareUpdateResult result
)
{
    switch (result)
    {
        case FIRMWARE_UPDATE_RESULT_NONE:
            return "NONE";
        case FIRMWARE_UPDATE_RESULT_SUCCESS:
            return "SUCCESS";
        case FIRMWARE_UPDATE_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";
        case FIRMWARE_UPDATE_RESULT_INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case FIRMWARE_UPDATE_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";
        case FIRMWARE_UPDATE_RESULT_UNAUTHORIZED:
            return "UNAUTHORIZED";
        case FIRMWARE_UPDATE_RESULT_NOT_READY:
            return "NOT_READY";
        case FIRMWARE_UPDATE_RESULT_BUSY:
            return "BUSY";
        case FIRMWARE_UPDATE_RESULT_INVALID_SESSION:
            return "INVALID_SESSION";
        case FIRMWARE_UPDATE_RESULT_OUT_OF_ORDER:
            return "OUT_OF_ORDER";
        case FIRMWARE_UPDATE_RESULT_TIMEOUT:
            return "TIMEOUT";
        case FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST:
            return "AUTHORIZATION_LOST";
        case FIRMWARE_UPDATE_RESULT_ABORTED:
            return "ABORTED";
        case FIRMWARE_UPDATE_RESULT_CRC_MISMATCH:
            return "CRC_MISMATCH";
        case FIRMWARE_UPDATE_RESULT_MEDIA_FAILURE:
            return "MEDIA_FAILURE";
        case FIRMWARE_UPDATE_RESULT_RECOVERY_CONFLICT:
            return "RECOVERY_CONFLICT";
        case FIRMWARE_UPDATE_RESULT_INTERNAL_ERROR:
            return "INTERNAL_ERROR";
        default:
            return "UNKNOWN";
    }
}
