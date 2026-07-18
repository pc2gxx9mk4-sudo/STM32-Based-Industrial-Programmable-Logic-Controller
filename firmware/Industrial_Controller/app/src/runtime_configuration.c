/**
 * @file runtime_configuration.c
 * @brief Implements exact schema parsing and startup source selection.
 */

#include "runtime_configuration.h"

#include "can_addressing.h"
#include "can_telemetry.h"

#include <limits.h>
#include <string.h>

#ifndef RUNTIME_CONFIGURATION_TEST_COUNTER_MAX
#define RUNTIME_CONFIGURATION_TEST_COUNTER_MAX UINT32_MAX
#endif

#define RUNTIME_CONFIGURATION_MAGIC              0x47464352UL
#define RUNTIME_CONFIGURATION_COMMON_LENGTH      20U
#define RUNTIME_CONFIGURATION_CHANNEL_LENGTH     32U
#define RUNTIME_CONFIGURATION_CHANNEL_0_OFFSET   20U
#define RUNTIME_CONFIGURATION_CHANNEL_1_OFFSET   52U

static RuntimeConfigurationSnapshot runtime_snapshot;

_Static_assert(
    RUNTIME_CONFIGURATION_PAYLOAD_LENGTH <=
        PERSISTENT_CONFIGURATION_MAX_PAYLOAD_LENGTH,
    "Runtime configuration exceeds persistent payload capacity"
);
_Static_assert(
    RUNTIME_CONFIGURATION_COMMON_LENGTH +
        (ANALOG_INPUT_BANK_MAX_CHANNELS *
         RUNTIME_CONFIGURATION_CHANNEL_LENGTH) ==
        RUNTIME_CONFIGURATION_PAYLOAD_LENGTH,
    "Runtime configuration layout length mismatch"
);

static void RuntimeConfiguration_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < RUNTIME_CONFIGURATION_TEST_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static uint16_t RuntimeConfiguration_ReadU16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] |
           ((uint16_t)bytes[1] << 8U);
}

static uint32_t RuntimeConfiguration_ReadU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void RuntimeConfiguration_WriteU16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)(value >> 8U);
}

static void RuntimeConfiguration_WriteU32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool RuntimeConfiguration_ChannelIsZero(
    const AnalogInputChannelConfiguration *channel
)
{
    return
        (channel->unit == (AnalogInputUnit)0) &&
        (channel->adc_max_raw == 0U) &&
        (channel->gain_numerator == 0U) &&
        (channel->gain_denominator == 0U) &&
        (channel->offset == 0) &&
        (channel->normal_min == 0) &&
        (channel->normal_max == 0) &&
        (channel->confirmation_ms == 0U) &&
        (channel->stale_timeout_ms == 0U);
}

static bool RuntimeConfiguration_ValuesAreStructurallyValid(
    const RuntimeConfigurationValues *values
)
{
    if ((values == NULL) ||
        (values->can_node_id < CAN_ADDRESSING_MIN_NODE_ID) ||
        (values->can_node_id > CAN_ADDRESSING_MAX_NODE_ID) ||
        (values->modbus_unit_address == 0U) ||
        (values->modbus_unit_address > 247U) ||
        (values->status_telemetry_period_ms <
            CAN_TELEMETRY_STATUS_PERIOD_MIN_MS) ||
        (values->status_telemetry_period_ms >
            CAN_TELEMETRY_STATUS_PERIOD_MAX_MS) ||
        (values->analog_telemetry_period_ms <
            CAN_TELEMETRY_ANALOG_PERIOD_MIN_MS) ||
        (values->analog_telemetry_period_ms >
            CAN_TELEMETRY_ANALOG_PERIOD_MAX_MS) ||
        (values->diagnostic_telemetry_period_ms <
            CAN_TELEMETRY_DIAGNOSTIC_PERIOD_MIN_MS) ||
        (values->diagnostic_telemetry_period_ms >
            CAN_TELEMETRY_DIAGNOSTIC_PERIOD_MAX_MS) ||
        (values->analog_inputs.channel_count == 0U) ||
        (values->analog_inputs.channel_count >
            ANALOG_INPUT_BANK_MAX_CHANNELS))
    {
        return false;
    }

    for (uint8_t channel = 0U;
         channel < ANALOG_INPUT_BANK_MAX_CHANNELS;
         channel++)
    {
        const AnalogInputChannelConfiguration *configuration =
            &values->analog_inputs.channels[channel];

        if (channel >= values->analog_inputs.channel_count)
        {
            if (!RuntimeConfiguration_ChannelIsZero(configuration))
            {
                return false;
            }
            continue;
        }

        if ((configuration->unit != ANALOG_INPUT_UNIT_MILLIVOLTS) &&
            (configuration->unit != ANALOG_INPUT_UNIT_MICROAMPS))
        {
            return false;
        }

        if ((configuration->adc_max_raw == 0U) ||
            (configuration->gain_numerator == 0U) ||
            (configuration->gain_denominator == 0U) ||
            (configuration->normal_min >= configuration->normal_max) ||
            (configuration->confirmation_ms == 0U) ||
            (configuration->stale_timeout_ms == 0U))
        {
            return false;
        }
    }

    return true;
}

static bool RuntimeConfiguration_LimitsAreValid(
    const RuntimeConfigurationAnalogLimits *limits
)
{
    return
        (limits != NULL) &&
        ((limits->expected_unit == ANALOG_INPUT_UNIT_MILLIVOLTS) ||
         (limits->expected_unit == ANALOG_INPUT_UNIT_MICROAMPS)) &&
        (limits->expected_adc_max_raw != 0U) &&
        (limits->gain_numerator_min != 0U) &&
        (limits->gain_numerator_min <= limits->gain_numerator_max) &&
        (limits->gain_denominator_min != 0U) &&
        (limits->gain_denominator_min <= limits->gain_denominator_max) &&
        (limits->offset_min <= limits->offset_max) &&
        (limits->normal_min_min <= limits->normal_min_max) &&
        (limits->normal_max_min <= limits->normal_max_max) &&
        (limits->confirmation_ms_min != 0U) &&
        (limits->confirmation_ms_min <= limits->confirmation_ms_max) &&
        (limits->stale_timeout_ms_min != 0U) &&
        (limits->stale_timeout_ms_min <= limits->stale_timeout_ms_max);
}

static bool RuntimeConfiguration_ChannelMeetsLimits(
    const AnalogInputChannelConfiguration *channel,
    const RuntimeConfigurationAnalogLimits *limits
)
{
    return
        (channel->unit == limits->expected_unit) &&
        (channel->adc_max_raw == limits->expected_adc_max_raw) &&
        (channel->gain_numerator >= limits->gain_numerator_min) &&
        (channel->gain_numerator <= limits->gain_numerator_max) &&
        (channel->gain_denominator >= limits->gain_denominator_min) &&
        (channel->gain_denominator <= limits->gain_denominator_max) &&
        (channel->offset >= limits->offset_min) &&
        (channel->offset <= limits->offset_max) &&
        (channel->normal_min >= limits->normal_min_min) &&
        (channel->normal_min <= limits->normal_min_max) &&
        (channel->normal_max >= limits->normal_max_min) &&
        (channel->normal_max <= limits->normal_max_max) &&
        (channel->confirmation_ms >= limits->confirmation_ms_min) &&
        (channel->confirmation_ms <= limits->confirmation_ms_max) &&
        (channel->stale_timeout_ms >= limits->stale_timeout_ms_min) &&
        (channel->stale_timeout_ms <= limits->stale_timeout_ms_max);
}

static bool RuntimeConfiguration_ValuesMeetPolicy(
    const RuntimeConfigurationValues *values,
    const RuntimeConfigurationPolicy *policy
)
{
    if (!RuntimeConfiguration_ValuesAreStructurallyValid(values) ||
        (policy == NULL) ||
        (values->analog_inputs.channel_count !=
            policy->defaults.analog_inputs.channel_count))
    {
        return false;
    }

    for (uint8_t channel = 0U;
         channel < values->analog_inputs.channel_count;
         channel++)
    {
        if (!RuntimeConfiguration_LimitsAreValid(
                &policy->analog_limits[channel]) ||
            !RuntimeConfiguration_ChannelMeetsLimits(
                &values->analog_inputs.channels[channel],
                &policy->analog_limits[channel]))
        {
            return false;
        }
    }

    return true;
}

static void RuntimeConfiguration_DecodeChannel(
    const uint8_t *bytes,
    AnalogInputChannelConfiguration *channel
)
{
    channel->unit = (AnalogInputUnit)bytes[0];
    channel->adc_max_raw = RuntimeConfiguration_ReadU16(&bytes[2]);
    channel->gain_numerator = RuntimeConfiguration_ReadU32(&bytes[4]);
    channel->gain_denominator = RuntimeConfiguration_ReadU32(&bytes[8]);
    channel->offset = (int32_t)RuntimeConfiguration_ReadU32(&bytes[12]);
    channel->normal_min = (int32_t)RuntimeConfiguration_ReadU32(&bytes[16]);
    channel->normal_max = (int32_t)RuntimeConfiguration_ReadU32(&bytes[20]);
    channel->confirmation_ms = RuntimeConfiguration_ReadU32(&bytes[24]);
    channel->stale_timeout_ms = RuntimeConfiguration_ReadU32(&bytes[28]);
}

static bool RuntimeConfiguration_Decode(
    const uint8_t *payload,
    size_t payload_length,
    const RuntimeConfigurationPolicy *policy,
    RuntimeConfigurationValues *values
)
{
    RuntimeConfigurationValues decoded = {0};

    if ((payload == NULL) ||
        (payload_length != RUNTIME_CONFIGURATION_PAYLOAD_LENGTH) ||
        (policy == NULL) ||
        (values == NULL) ||
        (RuntimeConfiguration_ReadU32(&payload[0]) !=
            RUNTIME_CONFIGURATION_MAGIC) ||
        (RuntimeConfiguration_ReadU16(&payload[4]) !=
            RUNTIME_CONFIGURATION_PAYLOAD_VERSION) ||
        (RuntimeConfiguration_ReadU16(&payload[6]) !=
            RUNTIME_CONFIGURATION_PAYLOAD_LENGTH) ||
        (payload[11] != 0U) ||
        (RuntimeConfiguration_ReadU16(&payload[18]) != 0U) ||
        (payload[21] != 0U) ||
        (payload[53] != 0U))
    {
        return false;
    }

    decoded.can_node_id = payload[8];
    decoded.modbus_unit_address = payload[9];
    decoded.analog_inputs.channel_count = payload[10];
    decoded.status_telemetry_period_ms =
        RuntimeConfiguration_ReadU16(&payload[12]);
    decoded.analog_telemetry_period_ms =
        RuntimeConfiguration_ReadU16(&payload[14]);
    decoded.diagnostic_telemetry_period_ms =
        RuntimeConfiguration_ReadU16(&payload[16]);

    RuntimeConfiguration_DecodeChannel(
        &payload[RUNTIME_CONFIGURATION_CHANNEL_0_OFFSET],
        &decoded.analog_inputs.channels[0]
    );
    RuntimeConfiguration_DecodeChannel(
        &payload[RUNTIME_CONFIGURATION_CHANNEL_1_OFFSET],
        &decoded.analog_inputs.channels[1]
    );

    if (!RuntimeConfiguration_ValuesMeetPolicy(&decoded, policy))
    {
        return false;
    }

    *values = decoded;
    return true;
}

static void RuntimeConfiguration_EncodeChannel(
    const AnalogInputChannelConfiguration *channel,
    uint8_t *bytes
)
{
    bytes[0] = (uint8_t)channel->unit;
    RuntimeConfiguration_WriteU16(&bytes[2], channel->adc_max_raw);
    RuntimeConfiguration_WriteU32(&bytes[4], channel->gain_numerator);
    RuntimeConfiguration_WriteU32(&bytes[8], channel->gain_denominator);
    RuntimeConfiguration_WriteU32(&bytes[12], (uint32_t)channel->offset);
    RuntimeConfiguration_WriteU32(&bytes[16], (uint32_t)channel->normal_min);
    RuntimeConfiguration_WriteU32(&bytes[20], (uint32_t)channel->normal_max);
    RuntimeConfiguration_WriteU32(&bytes[24], channel->confirmation_ms);
    RuntimeConfiguration_WriteU32(&bytes[28], channel->stale_timeout_ms);
}

static RuntimeConfigurationResult RuntimeConfiguration_MapDefaultResult(
    PersistentConfigurationLoadResult result
)
{
    switch (result)
    {
        case PERSISTENT_CONFIGURATION_LOAD_NOT_READY:
            return RUNTIME_CONFIGURATION_RESULT_DEFAULT_NOT_READY;
        case PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND:
            return RUNTIME_CONFIGURATION_RESULT_DEFAULT_NOT_FOUND;
        case PERSISTENT_CONFIGURATION_LOAD_SCHEMA_MISMATCH:
            return RUNTIME_CONFIGURATION_RESULT_DEFAULT_SCHEMA_MISMATCH;
        case PERSISTENT_CONFIGURATION_LOAD_CONFLICT:
            return RUNTIME_CONFIGURATION_RESULT_DEFAULT_CONFLICT;
        case PERSISTENT_CONFIGURATION_LOAD_IO_ERROR:
            return RUNTIME_CONFIGURATION_RESULT_DEFAULT_IO_ERROR;
        case PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT:
        case PERSISTENT_CONFIGURATION_LOAD_BUFFER_TOO_SMALL:
        case PERSISTENT_CONFIGURATION_LOAD_LOADED:
        case PERSISTENT_CONFIGURATION_LOAD_RECOVERED:
        default:
            return RUNTIME_CONFIGURATION_RESULT_DEFAULT_INVALID_PAYLOAD;
    }
}

bool RuntimeConfiguration_Init(
    const RuntimeConfigurationPolicy *policy
)
{
    uint8_t payload[RUNTIME_CONFIGURATION_PAYLOAD_LENGTH];
    size_t payload_length = 0U;
    RuntimeConfigurationValues loaded_values;
    const uint32_t initialization_attempts =
        runtime_snapshot.initialization_attempts;
    const uint32_t load_attempts = runtime_snapshot.load_attempts;
    const uint32_t persistent_loads = runtime_snapshot.persistent_loads;
    const uint32_t recovered_loads = runtime_snapshot.recovered_loads;
    const uint32_t default_fallbacks = runtime_snapshot.default_fallbacks;
    const uint32_t validation_failures = runtime_snapshot.validation_failures;
    const uint32_t required_failures = runtime_snapshot.required_failures;
    const uint32_t invalid_policy_failures =
        runtime_snapshot.invalid_policy_failures;

    memset(&runtime_snapshot, 0, sizeof(runtime_snapshot));
    runtime_snapshot.initialization_attempts = initialization_attempts;
    runtime_snapshot.load_attempts = load_attempts;
    runtime_snapshot.persistent_loads = persistent_loads;
    runtime_snapshot.recovered_loads = recovered_loads;
    runtime_snapshot.default_fallbacks = default_fallbacks;
    runtime_snapshot.validation_failures = validation_failures;
    runtime_snapshot.required_failures = required_failures;
    runtime_snapshot.invalid_policy_failures = invalid_policy_failures;
    RuntimeConfiguration_Increment(&runtime_snapshot.initialization_attempts);

    if ((policy == NULL) ||
        !RuntimeConfiguration_ValuesMeetPolicy(&policy->defaults, policy))
    {
        runtime_snapshot.last_result =
            RUNTIME_CONFIGURATION_RESULT_INVALID_POLICY;
        RuntimeConfiguration_Increment(
            &runtime_snapshot.invalid_policy_failures
        );
        return false;
    }

    runtime_snapshot.initialized = true;
    runtime_snapshot.values_available = true;
    runtime_snapshot.persistent_required = policy->persistent_required;
    runtime_snapshot.source = RUNTIME_CONFIGURATION_SOURCE_DEFAULT;
    runtime_snapshot.values = policy->defaults;

    memset(payload, 0, sizeof(payload));
    memset(&loaded_values, 0, sizeof(loaded_values));
    RuntimeConfiguration_Increment(&runtime_snapshot.load_attempts);
    runtime_snapshot.persistent_load_result =
        PersistentConfiguration_Load(
            RUNTIME_CONFIGURATION_SCHEMA_VERSION,
            payload,
            sizeof(payload),
            &payload_length
        );

    if ((runtime_snapshot.persistent_load_result ==
            PERSISTENT_CONFIGURATION_LOAD_LOADED) ||
        (runtime_snapshot.persistent_load_result ==
            PERSISTENT_CONFIGURATION_LOAD_RECOVERED))
    {
        if (RuntimeConfiguration_Decode(
                payload,
                payload_length,
                policy,
                &loaded_values))
        {
            runtime_snapshot.values = loaded_values;
            runtime_snapshot.source =
                RUNTIME_CONFIGURATION_SOURCE_PERSISTENT;
            runtime_snapshot.ready = true;
            RuntimeConfiguration_Increment(
                &runtime_snapshot.persistent_loads
            );

            if (runtime_snapshot.persistent_load_result ==
                PERSISTENT_CONFIGURATION_LOAD_RECOVERED)
            {
                runtime_snapshot.last_result =
                    RUNTIME_CONFIGURATION_RESULT_PERSISTENT_RECOVERED;
                RuntimeConfiguration_Increment(
                    &runtime_snapshot.recovered_loads
                );
            }
            else
            {
                runtime_snapshot.last_result =
                    RUNTIME_CONFIGURATION_RESULT_PERSISTENT_LOADED;
            }
            return true;
        }

        runtime_snapshot.last_result =
            RUNTIME_CONFIGURATION_RESULT_DEFAULT_INVALID_PAYLOAD;
        RuntimeConfiguration_Increment(
            &runtime_snapshot.validation_failures
        );
    }
    else
    {
        runtime_snapshot.last_result =
            RuntimeConfiguration_MapDefaultResult(
                runtime_snapshot.persistent_load_result
            );
    }

    runtime_snapshot.degraded = true;
    RuntimeConfiguration_Increment(&runtime_snapshot.default_fallbacks);

    if (policy->persistent_required)
    {
        runtime_snapshot.ready = false;
        runtime_snapshot.last_result =
            RUNTIME_CONFIGURATION_RESULT_REQUIRED_PERSISTENT_FAILURE;
        RuntimeConfiguration_Increment(&runtime_snapshot.required_failures);
        return false;
    }

    runtime_snapshot.ready = true;
    return true;
}

bool RuntimeConfiguration_GetValues(RuntimeConfigurationValues *values)
{
    if ((values == NULL) || !runtime_snapshot.values_available)
    {
        return false;
    }

    *values = runtime_snapshot.values;
    return true;
}

bool RuntimeConfiguration_GetSnapshot(
    RuntimeConfigurationSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = runtime_snapshot;
    return true;
}

bool RuntimeConfiguration_Serialize(
    const RuntimeConfigurationValues *values,
    uint8_t *payload,
    size_t payload_capacity
)
{
    if ((payload == NULL) ||
        (payload_capacity < RUNTIME_CONFIGURATION_PAYLOAD_LENGTH) ||
        !RuntimeConfiguration_ValuesAreStructurallyValid(values))
    {
        return false;
    }

    memset(payload, 0, RUNTIME_CONFIGURATION_PAYLOAD_LENGTH);
    RuntimeConfiguration_WriteU32(&payload[0], RUNTIME_CONFIGURATION_MAGIC);
    RuntimeConfiguration_WriteU16(
        &payload[4],
        RUNTIME_CONFIGURATION_PAYLOAD_VERSION
    );
    RuntimeConfiguration_WriteU16(
        &payload[6],
        RUNTIME_CONFIGURATION_PAYLOAD_LENGTH
    );
    payload[8] = values->can_node_id;
    payload[9] = values->modbus_unit_address;
    payload[10] = values->analog_inputs.channel_count;
    RuntimeConfiguration_WriteU16(
        &payload[12],
        values->status_telemetry_period_ms
    );
    RuntimeConfiguration_WriteU16(
        &payload[14],
        values->analog_telemetry_period_ms
    );
    RuntimeConfiguration_WriteU16(
        &payload[16],
        values->diagnostic_telemetry_period_ms
    );
    RuntimeConfiguration_EncodeChannel(
        &values->analog_inputs.channels[0],
        &payload[RUNTIME_CONFIGURATION_CHANNEL_0_OFFSET]
    );
    RuntimeConfiguration_EncodeChannel(
        &values->analog_inputs.channels[1],
        &payload[RUNTIME_CONFIGURATION_CHANNEL_1_OFFSET]
    );
    return true;
}

const char *RuntimeConfiguration_SourceToString(
    RuntimeConfigurationSource source
)
{
    switch (source)
    {
        case RUNTIME_CONFIGURATION_SOURCE_NONE:
            return "NONE";
        case RUNTIME_CONFIGURATION_SOURCE_DEFAULT:
            return "DEFAULT";
        case RUNTIME_CONFIGURATION_SOURCE_PERSISTENT:
            return "PERSISTENT";
        default:
            return "UNKNOWN";
    }
}

const char *RuntimeConfiguration_ResultToString(
    RuntimeConfigurationResult result
)
{
    switch (result)
    {
        case RUNTIME_CONFIGURATION_RESULT_NONE:
            return "NONE";
        case RUNTIME_CONFIGURATION_RESULT_PERSISTENT_LOADED:
            return "PERSISTENT_LOADED";
        case RUNTIME_CONFIGURATION_RESULT_PERSISTENT_RECOVERED:
            return "PERSISTENT_RECOVERED";
        case RUNTIME_CONFIGURATION_RESULT_DEFAULT_NOT_READY:
            return "DEFAULT_NOT_READY";
        case RUNTIME_CONFIGURATION_RESULT_DEFAULT_NOT_FOUND:
            return "DEFAULT_NOT_FOUND";
        case RUNTIME_CONFIGURATION_RESULT_DEFAULT_SCHEMA_MISMATCH:
            return "DEFAULT_SCHEMA_MISMATCH";
        case RUNTIME_CONFIGURATION_RESULT_DEFAULT_CONFLICT:
            return "DEFAULT_CONFLICT";
        case RUNTIME_CONFIGURATION_RESULT_DEFAULT_IO_ERROR:
            return "DEFAULT_IO_ERROR";
        case RUNTIME_CONFIGURATION_RESULT_DEFAULT_INVALID_PAYLOAD:
            return "DEFAULT_INVALID_PAYLOAD";
        case RUNTIME_CONFIGURATION_RESULT_REQUIRED_PERSISTENT_FAILURE:
            return "REQUIRED_PERSISTENT_FAILURE";
        case RUNTIME_CONFIGURATION_RESULT_INVALID_POLICY:
            return "INVALID_POLICY";
        default:
            return "UNKNOWN";
    }
}
