/**
 * @file firmware_update_coordinator.h
 * @brief Defines authorized ownership of staged firmware-update sessions.
 */

#ifndef FIRMWARE_UPDATE_COORDINATOR_H
#define FIRMWARE_UPDATE_COORDINATOR_H

#include "staged_image_storage.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Default inactivity timeout for a pre-finalize update session. */
#define FIRMWARE_UPDATE_DEFAULT_TIMEOUT_MS 5000U

/** @brief Minimum accepted inactivity timeout. */
#define FIRMWARE_UPDATE_MIN_TIMEOUT_MS 1000U

/** @brief Maximum accepted inactivity timeout. */
#define FIRMWARE_UPDATE_MAX_TIMEOUT_MS 60000U

/** @brief Read-only target policy callback for current maintenance authority. */
typedef bool (*FirmwareUpdateAuthorizationFunction)(void *context);

/** @brief Coordinator lifecycle state. */
typedef enum
{
    FIRMWARE_UPDATE_STATE_DISABLED = 0,
    FIRMWARE_UPDATE_STATE_IDLE,
    FIRMWARE_UPDATE_STATE_PREPARING,
    FIRMWARE_UPDATE_STATE_READY_FOR_DATA,
    FIRMWARE_UPDATE_STATE_WRITING,
    FIRMWARE_UPDATE_STATE_FINALIZING,
    FIRMWARE_UPDATE_STATE_ABORTING,
    FIRMWARE_UPDATE_STATE_COMPLETE,
    FIRMWARE_UPDATE_STATE_FAILED
} FirmwareUpdateState;

/** @brief Stable result retained for the latest coordinator operation. */
typedef enum
{
    FIRMWARE_UPDATE_RESULT_NONE = 0,
    FIRMWARE_UPDATE_RESULT_SUCCESS,
    FIRMWARE_UPDATE_RESULT_IN_PROGRESS,
    FIRMWARE_UPDATE_RESULT_INVALID_CONFIGURATION,
    FIRMWARE_UPDATE_RESULT_INVALID_ARGUMENT,
    FIRMWARE_UPDATE_RESULT_UNAUTHORIZED,
    FIRMWARE_UPDATE_RESULT_NOT_READY,
    FIRMWARE_UPDATE_RESULT_BUSY,
    FIRMWARE_UPDATE_RESULT_INVALID_SESSION,
    FIRMWARE_UPDATE_RESULT_OUT_OF_ORDER,
    FIRMWARE_UPDATE_RESULT_TIMEOUT,
    FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST,
    FIRMWARE_UPDATE_RESULT_ABORTED,
    FIRMWARE_UPDATE_RESULT_CRC_MISMATCH,
    FIRMWARE_UPDATE_RESULT_MEDIA_FAILURE,
    FIRMWARE_UPDATE_RESULT_RECOVERY_CONFLICT,
    FIRMWARE_UPDATE_RESULT_INTERNAL_ERROR
} FirmwareUpdateResult;

/** @brief Fixed coordinator policy supplied during initialization. */
typedef struct
{
    FirmwareUpdateAuthorizationFunction authorization_function;
    void *authorization_context;
    uint32_t inactivity_timeout_ms;
} FirmwareUpdateCoordinatorConfiguration;

/** @brief Cached, media-free update-coordinator diagnostic snapshot. */
typedef struct
{
    bool initialized;
    bool ready;
    bool authorized_now;
    bool session_active;
    FirmwareUpdateState state;
    FirmwareUpdateResult last_result;
    StagedImagePhase staged_phase;
    StagedImageResult staged_result;
    StagedImageSlot target_slot;
    uint8_t client_id;
    uint8_t session_token;
    uint32_t inactivity_timeout_ms;
    uint32_t last_activity_ms;
    uint32_t expected_length;
    uint32_t received_length;
    uint32_t initialization_attempts;
    uint32_t open_requests;
    uint32_t accepted_opens;
    uint32_t keepalive_requests;
    uint32_t accepted_keepalives;
    uint32_t write_requests;
    uint32_t accepted_writes;
    uint32_t finalize_requests;
    uint32_t accepted_finalizations;
    uint32_t abort_requests;
    uint32_t accepted_aborts;
    uint32_t completed_sessions;
    uint32_t timeout_count;
    uint32_t authorization_loss_count;
    uint32_t unauthorized_rejections;
    uint32_t invalid_session_rejections;
    uint32_t invalid_argument_rejections;
    uint32_t busy_rejections;
    uint32_t storage_failure_count;
    uint32_t internal_error_count;
} FirmwareUpdateCoordinatorSnapshot;

/**
 * @brief Initializes update-session policy without modifying staged media.
 *
 * @param configuration Fixed authorization and timeout policy.
 * @return true when configuration was accepted; otherwise false.
 */
bool FirmwareUpdateCoordinator_Init(
    const FirmwareUpdateCoordinatorConfiguration *configuration
);

/**
 * @brief Opens one exclusive, authorized staged-image update session.
 *
 * @param client_id Nonzero transport-level client identifier.
 * @param slot Eligible alternate staged-image slot.
 * @param manifest Complete structurally validated candidate manifest fields.
 * @param now_ms Current monotonic millisecond tick.
 * @param session_token Receives a newly allocated nonzero token.
 * @return true when staged preparation was accepted; otherwise false.
 */
bool FirmwareUpdateCoordinator_Open(
    uint8_t client_id,
    StagedImageSlot slot,
    const StagedImageManifest *manifest,
    uint32_t now_ms,
    uint8_t *session_token
);

/** @brief Refreshes a valid pre-finalize session inactivity timer. */
bool FirmwareUpdateCoordinator_KeepAlive(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t now_ms
);

/** @brief Submits one sequential page-bounded image chunk. */
bool FirmwareUpdateCoordinator_Write(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t offset,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
);

/** @brief Starts the one-way commit-last finalization boundary. */
bool FirmwareUpdateCoordinator_Finalize(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t now_ms
);

/** @brief Invalidates ownership and requests cooperative pre-finalize abort. */
bool FirmwareUpdateCoordinator_Abort(
    uint8_t client_id,
    uint8_t session_token
);

/** @brief Observes authorization, timeout, and cached staged-storage state. */
void FirmwareUpdateCoordinator_Process(uint32_t now_ms);

/** @brief Returns true when configuration and staged storage are ready. */
bool FirmwareUpdateCoordinator_IsReady(void);

/** @brief Copies the cached diagnostic snapshot without media access. */
bool FirmwareUpdateCoordinator_GetSnapshot(
    FirmwareUpdateCoordinatorSnapshot *snapshot
);

/** @brief Converts a coordinator state to a stable English string. */
const char *FirmwareUpdateCoordinator_StateToString(
    FirmwareUpdateState state
);

/** @brief Converts a coordinator result to a stable English string. */
const char *FirmwareUpdateCoordinator_ResultToString(
    FirmwareUpdateResult result
);

#endif /* FIRMWARE_UPDATE_COORDINATOR_H */
