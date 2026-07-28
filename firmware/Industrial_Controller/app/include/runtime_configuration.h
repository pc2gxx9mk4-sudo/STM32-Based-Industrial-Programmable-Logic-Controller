/**
 * @file runtime_configuration.h
 * @brief Defines startup-only persistent application configuration schema 1.
 */

#ifndef RUNTIME_CONFIGURATION_H
#define RUNTIME_CONFIGURATION_H

#include "analog_input_bank.h"
#include "persistent_configuration.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RUNTIME_CONFIGURATION_SCHEMA_VERSION   1U
#define RUNTIME_CONFIGURATION_PAYLOAD_VERSION  1U
#define RUNTIME_CONFIGURATION_PAYLOAD_LENGTH   84U

/** @brief Selected source of the immutable startup values. */
typedef enum
{
    RUNTIME_CONFIGURATION_SOURCE_NONE = 0,
    RUNTIME_CONFIGURATION_SOURCE_DEFAULT,
    RUNTIME_CONFIGURATION_SOURCE_PERSISTENT
} RuntimeConfigurationSource;

/** @brief Stable result of the latest initialization attempt. */
typedef enum
{
    RUNTIME_CONFIGURATION_RESULT_NONE = 0,
    RUNTIME_CONFIGURATION_RESULT_PERSISTENT_LOADED,
    RUNTIME_CONFIGURATION_RESULT_PERSISTENT_RECOVERED,
    RUNTIME_CONFIGURATION_RESULT_DEFAULT_NOT_READY,
    RUNTIME_CONFIGURATION_RESULT_DEFAULT_NOT_FOUND,
    RUNTIME_CONFIGURATION_RESULT_DEFAULT_SCHEMA_MISMATCH,
    RUNTIME_CONFIGURATION_RESULT_DEFAULT_CONFLICT,
    RUNTIME_CONFIGURATION_RESULT_DEFAULT_IO_ERROR,
    RUNTIME_CONFIGURATION_RESULT_DEFAULT_INVALID_PAYLOAD,
    RUNTIME_CONFIGURATION_RESULT_REQUIRED_PERSISTENT_FAILURE,
    RUNTIME_CONFIGURATION_RESULT_INVALID_POLICY
} RuntimeConfigurationResult;

/** @brief Immutable application settings applied before consumers initialize. */
typedef struct
{
    uint8_t can_node_id;
    uint8_t modbus_unit_address;
    uint16_t status_telemetry_period_ms;
    uint16_t analog_telemetry_period_ms;
    uint16_t diagnostic_telemetry_period_ms;
    AnalogInputBankConfiguration analog_inputs;
} RuntimeConfigurationValues;

/** @brief Product-profile limits for one persisted analog record. */
typedef struct
{
    AnalogInputUnit expected_unit;
    uint16_t expected_adc_max_raw;
    uint32_t gain_numerator_min;
    uint32_t gain_numerator_max;
    uint32_t gain_denominator_min;
    uint32_t gain_denominator_max;
    int32_t offset_min;
    int32_t offset_max;
    int32_t normal_min_min;
    int32_t normal_min_max;
    int32_t normal_max_min;
    int32_t normal_max_max;
    uint32_t confirmation_ms_min;
    uint32_t confirmation_ms_max;
    uint32_t stale_timeout_ms_min;
    uint32_t stale_timeout_ms_max;
} RuntimeConfigurationAnalogLimits;

/** @brief Reviewed default and persistence policy for one hardware profile. */
typedef struct
{
    bool persistent_required;
    RuntimeConfigurationValues defaults;
    RuntimeConfigurationAnalogLimits
        analog_limits[ANALOG_INPUT_BANK_MAX_CHANNELS];
} RuntimeConfigurationPolicy;

/** @brief Cached startup diagnostics and active immutable values. */
typedef struct
{
    bool initialized;
    bool ready;
    bool values_available;
    bool persistent_required;
    bool degraded;
    RuntimeConfigurationSource source;
    RuntimeConfigurationResult last_result;
    PersistentConfigurationLoadResult persistent_load_result;
    RuntimeConfigurationValues values;
    uint32_t initialization_attempts;
    uint32_t load_attempts;
    uint32_t persistent_loads;
    uint32_t recovered_loads;
    uint32_t default_fallbacks;
    uint32_t validation_failures;
    uint32_t required_failures;
    uint32_t invalid_policy_failures;
} RuntimeConfigurationSnapshot;

/** @brief Loads, validates, and atomically selects startup values. */
bool RuntimeConfiguration_Init(
    const RuntimeConfigurationPolicy *policy
);

/** @brief Copies selected values, including safe diagnostic defaults. */
bool RuntimeConfiguration_GetValues(
    RuntimeConfigurationValues *values
);

/** @brief Copies the cached configuration diagnostic snapshot. */
bool RuntimeConfiguration_GetSnapshot(
    RuntimeConfigurationSnapshot *snapshot
);

/** @brief Serializes one structurally valid schema-1 payload. */
bool RuntimeConfiguration_Serialize(
    const RuntimeConfigurationValues *values,
    uint8_t *payload,
    size_t payload_capacity
);

const char *RuntimeConfiguration_SourceToString(
    RuntimeConfigurationSource source
);

const char *RuntimeConfiguration_ResultToString(
    RuntimeConfigurationResult result
);

#endif /* RUNTIME_CONFIGURATION_H */
