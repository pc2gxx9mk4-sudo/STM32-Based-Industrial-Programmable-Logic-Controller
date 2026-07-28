/**
 * @file persistent_configuration.h
 * @brief Defines the versioned dual-slot persistent configuration store.
 */

#ifndef PERSISTENT_CONFIGURATION_H
#define PERSISTENT_CONFIGURATION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Maximum serialized application payload size. */
#define PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH 192U

/** @brief Logical configuration slot identifier. */
typedef enum
{
    PERSISTENT_CONFIGURATION_SLOT_NONE = 0,
    PERSISTENT_CONFIGURATION_SLOT_A,
    PERSISTENT_CONFIGURATION_SLOT_B
} PersistentConfigurationSlot;

/** @brief Result of one persistent configuration load operation. */
typedef enum
{
    PERSISTENT_CONFIGURATION_LOAD_LOADED = 0,
    PERSISTENT_CONFIGURATION_LOAD_RECOVERED,
    PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND,
    PERSISTENT_CONFIGURATION_LOAD_NOT_READY,
    PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT,
    PERSISTENT_CONFIGURATION_LOAD_SCHEMA_MISMATCH,
    PERSISTENT_CONFIGURATION_LOAD_CONFLICT,
    PERSISTENT_CONFIGURATION_LOAD_BUFFER_TOO_SMALL,
    PERSISTENT_CONFIGURATION_LOAD_IO_ERROR
} PersistentConfigurationLoadResult;

/** @brief Result of one persistent configuration store operation. */
typedef enum
{
    PERSISTENT_CONFIGURATION_STORE_STORED = 0,
    PERSISTENT_CONFIGURATION_STORE_UNCHANGED,
    PERSISTENT_CONFIGURATION_STORE_NOT_READY,
    PERSISTENT_CONFIGURATION_STORE_INVALID_ARGUMENT,
    PERSISTENT_CONFIGURATION_STORE_CONFLICT,
    PERSISTENT_CONFIGURATION_STORE_IO_ERROR,
    PERSISTENT_CONFIGURATION_STORE_VERIFICATION_FAILED
} PersistentConfigurationStoreResult;

/** @brief Read-only persistent configuration diagnostic snapshot. */
typedef struct
{
    bool initialized;
    bool ready;
    bool slot_a_valid;
    bool slot_b_valid;
    PersistentConfigurationSlot active_slot;
    uint16_t active_schema_version;
    uint16_t active_payload_length;
    uint32_t active_generation;
    uint32_t load_attempts;
    uint32_t successful_loads;
    uint32_t store_attempts;
    uint32_t successful_stores;
    uint32_t unchanged_stores;
    uint32_t recovery_loads;
    uint32_t not_found_results;
    uint32_t format_failures;
    uint32_t crc_failures;
    uint32_t schema_mismatches;
    uint32_t conflicts;
    uint32_t capacity_failures;
    uint32_t io_failures;
    uint32_t verification_failures;
    uint32_t invalid_argument_failures;
} PersistentConfigurationSnapshot;

/**
 * @brief Initializes configuration media inspection.
 *
 * The F-RAM device must already be ready. Initialization never writes media.
 *
 * @return true when the F-RAM is ready and both slots can be inspected;
 * otherwise false.
 */
bool PersistentConfiguration_Init(void);

/**
 * @brief Loads the newest valid record matching an expected schema.
 *
 * Caller outputs remain unchanged unless the operation returns LOADED or
 * RECOVERED.
 *
 * @param expected_schema_version Required nonzero application schema.
 * @param payload Destination buffer.
 * @param payload_capacity Destination capacity in bytes.
 * @param payload_length Destination for the exact loaded length.
 * @return Explicit load result.
 */
PersistentConfigurationLoadResult PersistentConfiguration_Load(
    uint16_t expected_schema_version,
    uint8_t *payload,
    size_t payload_capacity,
    size_t *payload_length
);

/**
 * @brief Atomically stores one versioned payload in the inactive slot.
 *
 * @param schema_version Nonzero application schema version.
 * @param payload Source payload.
 * @param payload_length Payload length from 1 to 192 bytes.
 * @return Explicit store result.
 */
PersistentConfigurationStoreResult PersistentConfiguration_Store(
    uint16_t schema_version,
    const uint8_t *payload,
    size_t payload_length
);

/**
 * @brief Calculates the frozen CRC-32/ISO-HDLC value.
 *
 * A null pointer is accepted only when length is zero. Invalid input returns
 * zero.
 *
 * @param data Input bytes.
 * @param length Number of input bytes.
 * @return CRC32 value, or zero for invalid input.
 */
uint32_t PersistentConfiguration_CalculateCrc32(
    const uint8_t *data,
    size_t length
);

/**
 * @brief Copies the current configuration diagnostics.
 *
 * @param snapshot Destination snapshot.
 * @return true for a non-null destination; otherwise false.
 */
bool PersistentConfiguration_GetSnapshot(
    PersistentConfigurationSnapshot *snapshot
);

/** @brief Converts a slot identifier to a diagnostic string. */
const char *PersistentConfiguration_SlotToString(
    PersistentConfigurationSlot slot
);

#endif /* PERSISTENT_CONFIGURATION_H */
