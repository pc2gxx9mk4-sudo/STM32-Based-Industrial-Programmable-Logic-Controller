/**
 * @file boot_metadata_store.h
 * @brief Defines the commit-last F-RAM boot metadata journal.
 */

#ifndef BOOT_METADATA_STORE_H
#define BOOT_METADATA_STORE_H

#include "boot_metadata.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief First byte owned by the boot metadata journal. */
#define BOOT_METADATA_STORE_BASE_ADDRESS 0x0800U

/** @brief Number of redundant journal records. */
#define BOOT_METADATA_STORE_RECORD_COUNT 8U

/** @brief Exact serialized record length. */
#define BOOT_METADATA_STORE_RECORD_LENGTH 128U

/** @brief Stable result of initialization, load, or store. */
typedef enum
{
    BOOT_METADATA_STORE_RESULT_NONE = 0,
    BOOT_METADATA_STORE_RESULT_READY,
    BOOT_METADATA_STORE_RESULT_NOT_FOUND,
    BOOT_METADATA_STORE_RESULT_LOADED,
    BOOT_METADATA_STORE_RESULT_STORED,
    BOOT_METADATA_STORE_RESULT_INVALID_ARGUMENT,
    BOOT_METADATA_STORE_RESULT_NOT_READY,
    BOOT_METADATA_STORE_RESULT_INVALID_METADATA,
    BOOT_METADATA_STORE_RESULT_CORRUPT,
    BOOT_METADATA_STORE_RESULT_CONFLICT,
    BOOT_METADATA_STORE_RESULT_IO_ERROR,
    BOOT_METADATA_STORE_RESULT_VERIFICATION_FAILED
} BootMetadataStoreResult;

/** @brief Cached read-only journal diagnostics. */
typedef struct
{
    bool initialized;
    bool ready;
    bool has_record;
    bool recovered;
    bool generation_conflict;
    uint8_t active_record_index;
    BootMetadataState active_state;
    BootMetadataStoreResult last_result;
    uint32_t active_generation;
    uint32_t initialization_attempts;
    uint32_t load_attempts;
    uint32_t successful_loads;
    uint32_t store_attempts;
    uint32_t successful_stores;
    uint32_t read_operations;
    uint32_t write_operations;
    uint32_t bytes_read;
    uint32_t bytes_written;
    uint32_t valid_records;
    uint32_t empty_records;
    uint32_t uncommitted_records;
    uint32_t format_failures;
    uint32_t semantic_failures;
    uint32_t crc_failures;
    uint32_t conflicts;
    uint32_t io_failures;
    uint32_t verification_failures;
    uint32_t invalid_argument_failures;
} BootMetadataStoreSnapshot;

/** @brief Performs a read-only scan of the complete boot journal. */
bool BootMetadataStore_Init(void);

/** @brief Loads the newest valid metadata and its media generation. */
BootMetadataStoreResult BootMetadataStore_Load(
    BootMetadata *metadata,
    uint32_t *generation
);

/** @brief Stores one semantically valid transition using commit-last order. */
BootMetadataStoreResult BootMetadataStore_Store(
    const BootMetadata *metadata
);

/** @brief Copies cached diagnostics without media access. */
bool BootMetadataStore_GetSnapshot(
    BootMetadataStoreSnapshot *snapshot
);

/** @brief Converts a store result to a stable English string. */
const char *BootMetadataStore_ResultToString(
    BootMetadataStoreResult result
);

_Static_assert(
    BOOT_METADATA_STORE_BASE_ADDRESS +
    (BOOT_METADATA_STORE_RECORD_COUNT *
     BOOT_METADATA_STORE_RECORD_LENGTH) == 0x0C00U,
    "Boot metadata journal allocation changed"
);

#endif /* BOOT_METADATA_STORE_H */
