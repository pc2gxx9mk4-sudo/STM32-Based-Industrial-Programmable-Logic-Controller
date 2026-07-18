/**
 * @file bootloader_executor.h
 * @brief Coordinates authenticated install, trial, rollback, and jump policy.
 */

#ifndef BOOTLOADER_EXECUTOR_H
#define BOOTLOADER_EXECUTOR_H

#include "boot_metadata.h"
#include "staged_image_storage.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Image byte source selected for authentication/programming. */
typedef enum
{
    BOOTLOADER_IMAGE_SOURCE_STAGING_A = 0,
    BOOTLOADER_IMAGE_SOURCE_STAGING_B,
    BOOTLOADER_IMAGE_SOURCE_RECOVERY,
    BOOTLOADER_IMAGE_SOURCE_INTERNAL
} BootloaderImageSource;

/** @brief Generic asynchronous port-operation status. */
typedef enum
{
    BOOTLOADER_OPERATION_IDLE = 0,
    BOOTLOADER_OPERATION_BUSY,
    BOOTLOADER_OPERATION_SUCCESS,
    BOOTLOADER_OPERATION_FAILED
} BootloaderOperationStatus;

/** @brief Platform/storage operations invoked only by the executor. */
typedef struct
{
    bool (*load_metadata)(BootMetadata *metadata, void *context);
    bool (*store_metadata)(const BootMetadata *metadata, void *context);
    bool (*get_staged_manifest)(
        StagedImageSlot slot,
        StagedImageManifest *manifest,
        uint32_t *generation,
        void *context
    );
    bool (*get_recovery_manifest)(
        StagedImageManifest *manifest,
        uint32_t *generation,
        void *context
    );
    bool (*start_authentication)(
        BootloaderImageSource source,
        const StagedImageManifest *manifest,
        uint32_t generation,
        void *context
    );
    void (*process_authentication)(void *context);
    BootloaderOperationStatus (*get_authentication_status)(
        BootImageIdentity *identity,
        void *context
    );
    bool (*start_recovery_create)(
        const StagedImageManifest *manifest,
        uint32_t generation,
        void *context
    );
    void (*process_recovery_create)(uint32_t now_ms, void *context);
    BootloaderOperationStatus (*get_recovery_create_status)(void *context);
    bool (*start_internal_program)(
        BootloaderImageSource source,
        uint32_t image_length,
        void *context
    );
    void (*process_internal_program)(void *context);
    BootloaderOperationStatus (*get_internal_program_status)(void *context);
    bool (*read_application_vectors)(
        uint32_t *initial_msp,
        uint32_t *reset_handler,
        void *context
    );
    bool (*request_jump)(
        uint32_t initial_msp,
        uint32_t reset_handler,
        void *context
    );
    void *context;
} BootloaderExecutorPort;

/** @brief High-level executor state retained for diagnostics. */
typedef enum
{
    BOOTLOADER_EXECUTOR_STATE_DISABLED = 0,
    BOOTLOADER_EXECUTOR_STATE_SELECTING_ACTION,
    BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE,
    BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CONFIRMED_INTERNAL,
    BOOTLOADER_EXECUTOR_STATE_CREATING_RECOVERY,
    BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_RECOVERY,
    BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_CANDIDATE,
    BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_CANDIDATE_INTERNAL,
    BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_TRIAL_INTERNAL,
    BOOTLOADER_EXECUTOR_STATE_PREPARING_TRIAL,
    BOOTLOADER_EXECUTOR_STATE_PROGRAMMING_ROLLBACK,
    BOOTLOADER_EXECUTOR_STATE_AUTHENTICATING_ROLLBACK_INTERNAL,
    BOOTLOADER_EXECUTOR_STATE_VALIDATING_JUMP,
    BOOTLOADER_EXECUTOR_STATE_JUMP_REQUESTED,
    BOOTLOADER_EXECUTOR_STATE_RECOVERY_HOLD
} BootloaderExecutorState;

/** @brief Stable executor result. */
typedef enum
{
    BOOTLOADER_EXECUTOR_RESULT_NONE = 0,
    BOOTLOADER_EXECUTOR_RESULT_IN_PROGRESS,
    BOOTLOADER_EXECUTOR_RESULT_JUMP_REQUESTED,
    BOOTLOADER_EXECUTOR_RESULT_RECOVERY_HOLD,
    BOOTLOADER_EXECUTOR_RESULT_INVALID_CONFIGURATION,
    BOOTLOADER_EXECUTOR_RESULT_METADATA_LOAD_FAILED,
    BOOTLOADER_EXECUTOR_RESULT_INVALID_METADATA,
    BOOTLOADER_EXECUTOR_RESULT_DESCRIPTOR_NOT_FOUND,
    BOOTLOADER_EXECUTOR_RESULT_DESCRIPTOR_MISMATCH,
    BOOTLOADER_EXECUTOR_RESULT_AUTHENTICATION_FAILED,
    BOOTLOADER_EXECUTOR_RESULT_RECOVERY_CREATE_FAILED,
    BOOTLOADER_EXECUTOR_RESULT_INTERNAL_PROGRAM_FAILED,
    BOOTLOADER_EXECUTOR_RESULT_POLICY_FAILED,
    BOOTLOADER_EXECUTOR_RESULT_METADATA_STORE_FAILED,
    BOOTLOADER_EXECUTOR_RESULT_VECTOR_READ_FAILED,
    BOOTLOADER_EXECUTOR_RESULT_VECTOR_INVALID,
    BOOTLOADER_EXECUTOR_RESULT_JUMP_REJECTED
} BootloaderExecutorResult;

/** @brief Cached executor state, progress, and safety counters. */
typedef struct
{
    bool initialized;
    bool metadata_loaded;
    bool operation_started;
    BootloaderExecutorState state;
    BootloaderExecutorResult last_result;
    BootMetadataState metadata_state;
    BootloaderImageSource active_source;
    uint32_t process_calls;
    uint32_t metadata_loads;
    uint32_t metadata_store_attempts;
    uint32_t metadata_stores;
    uint32_t authentication_starts;
    uint32_t authenticated_images;
    uint32_t recovery_create_starts;
    uint32_t recovery_creations;
    uint32_t internal_program_starts;
    uint32_t internal_programs;
    uint32_t trial_preparations;
    uint32_t jump_validations;
    uint32_t jump_requests;
    uint32_t recovery_entries;
    uint32_t failures;
} BootloaderExecutorSnapshot;

/** @brief Loads durable state and selects the first fail-closed action. */
bool BootloaderExecutor_Init(const BootloaderExecutorPort *port);

/** @brief Advances at most one underlying operation step. */
void BootloaderExecutor_Process(uint32_t now_ms);

/** @brief Copies cached diagnostics. */
bool BootloaderExecutor_GetSnapshot(BootloaderExecutorSnapshot *snapshot);

/** @brief Converts state to a stable English string. */
const char *BootloaderExecutor_StateToString(BootloaderExecutorState state);

/** @brief Converts result to a stable English string. */
const char *BootloaderExecutor_ResultToString(BootloaderExecutorResult result);

#endif /* BOOTLOADER_EXECUTOR_H */
