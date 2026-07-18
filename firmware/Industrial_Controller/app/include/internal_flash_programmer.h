/**
 * @file internal_flash_programmer.h
 * @brief Programs only the STM32F446RE production application partition.
 */

#ifndef INTERNAL_FLASH_PROGRAMMER_H
#define INTERNAL_FLASH_PROGRAMMER_H

#include "boot_jump.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Maximum source/program/readback bytes handled per process call. */
#define INTERNAL_FLASH_PROGRAMMER_CHUNK_SIZE 256U

/** @brief Number of physical sectors owned by the application partition. */
#define INTERNAL_FLASH_PROGRAMMER_SECTOR_COUNT 4U

/** @brief Reads exact source image bytes at a zero-based offset. */
typedef bool (*InternalFlashSourceReadCallback)(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
);

/** @brief Target Flash operations supplied by the platform adapter. */
typedef struct
{
    bool (*supply_safe)(void *context);
    bool (*unlock)(void *context);
    bool (*erase_sector)(uint8_t sector, void *context);
    bool (*program_word)(uint32_t address, uint32_t value, void *context);
    bool (*read)(
        uint32_t address,
        uint8_t *data,
        size_t length,
        void *context
    );
    bool (*lock)(void *context);
    void *context;
} InternalFlashProgrammerPort;

/** @brief Cooperative internal programming phase. */
typedef enum
{
    INTERNAL_FLASH_PROGRAMMER_STATE_DISABLED = 0,
    INTERNAL_FLASH_PROGRAMMER_STATE_IDLE,
    INTERNAL_FLASH_PROGRAMMER_STATE_ERASING,
    INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING,
    INTERNAL_FLASH_PROGRAMMER_STATE_COMPLETE,
    INTERNAL_FLASH_PROGRAMMER_STATE_FAILED
} InternalFlashProgrammerState;

/** @brief Stable internal programming result. */
typedef enum
{
    INTERNAL_FLASH_PROGRAMMER_RESULT_NONE = 0,
    INTERNAL_FLASH_PROGRAMMER_RESULT_READY,
    INTERNAL_FLASH_PROGRAMMER_RESULT_IN_PROGRESS,
    INTERNAL_FLASH_PROGRAMMER_RESULT_SUCCESS,
    INTERNAL_FLASH_PROGRAMMER_RESULT_INVALID_CONFIGURATION,
    INTERNAL_FLASH_PROGRAMMER_RESULT_INVALID_ARGUMENT,
    INTERNAL_FLASH_PROGRAMMER_RESULT_NOT_READY,
    INTERNAL_FLASH_PROGRAMMER_RESULT_BUSY,
    INTERNAL_FLASH_PROGRAMMER_RESULT_UNSAFE_SUPPLY,
    INTERNAL_FLASH_PROGRAMMER_RESULT_SOURCE_FAILURE,
    INTERNAL_FLASH_PROGRAMMER_RESULT_UNLOCK_FAILURE,
    INTERNAL_FLASH_PROGRAMMER_RESULT_ERASE_FAILURE,
    INTERNAL_FLASH_PROGRAMMER_RESULT_PROGRAM_FAILURE,
    INTERNAL_FLASH_PROGRAMMER_RESULT_LOCK_FAILURE,
    INTERNAL_FLASH_PROGRAMMER_RESULT_READBACK_FAILURE,
    INTERNAL_FLASH_PROGRAMMER_RESULT_VERIFY_MISMATCH
} InternalFlashProgrammerResult;

/** @brief Cached diagnostics for application-partition programming. */
typedef struct
{
    bool initialized;
    bool ready;
    InternalFlashProgrammerState state;
    InternalFlashProgrammerResult last_result;
    uint8_t next_sector;
    uint32_t image_length;
    uint32_t programmed_length;
    uint32_t initialization_attempts;
    uint32_t start_requests;
    uint32_t accepted_starts;
    uint32_t supply_checks;
    uint32_t unsafe_supply_rejections;
    uint32_t unlock_attempts;
    uint32_t lock_attempts;
    uint32_t erase_attempts;
    uint32_t erased_sectors;
    uint32_t source_read_attempts;
    uint32_t successful_source_reads;
    uint32_t program_word_attempts;
    uint32_t programmed_words;
    uint32_t readback_attempts;
    uint32_t verified_chunks;
    uint32_t bytes_programmed;
    uint32_t busy_rejections;
    uint32_t invalid_requests;
    uint32_t failures;
} InternalFlashProgrammerSnapshot;

/** @brief Initializes an immutable target Flash port. */
bool InternalFlashProgrammer_Init(
    const InternalFlashProgrammerPort *port
);

/** @brief Starts a complete sectors 4–7 replacement operation. */
bool InternalFlashProgrammer_Start(
    uint32_t image_length,
    InternalFlashSourceReadCallback source_read,
    void *source_context
);

/** @brief Advances one sector erase or one 256-byte program/readback chunk. */
void InternalFlashProgrammer_Process(void);

/** @brief Copies cached diagnostics without accessing Flash. */
bool InternalFlashProgrammer_GetSnapshot(
    InternalFlashProgrammerSnapshot *snapshot
);

/** @brief Converts state to a stable English string. */
const char *InternalFlashProgrammer_StateToString(
    InternalFlashProgrammerState state
);

/** @brief Converts result to a stable English string. */
const char *InternalFlashProgrammer_ResultToString(
    InternalFlashProgrammerResult result
);

#endif /* INTERNAL_FLASH_PROGRAMMER_H */
