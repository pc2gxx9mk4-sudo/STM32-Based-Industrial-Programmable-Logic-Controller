/**
 * @file runtime_configuration_host_test.c
 * @brief Host fault-injection coverage for immutable runtime configuration.
 */

#include "runtime_configuration.h"

#include "can_addressing.h"
#include "can_protocol_definition.h"
#include "can_update_transport.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static PersistentConfigurationLoadResult host_load_result;
static uint8_t host_payload[RUNTIME_CONFIGURATION_PAYLOAD_LENGTH];
static size_t host_payload_length;
static uint32_t host_load_call_count;
static uint32_t host_boundary_case_count;
static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

static void HostWriteU16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)(value >> 8U);
}

static void HostWriteU32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)(value >> 24U);
}

static RuntimeConfigurationValues HostValues(void)
{
    RuntimeConfigurationValues values;

    memset(&values, 0, sizeof(values));
    values.can_node_id = 1U;
    values.modbus_unit_address = 1U;
    values.status_telemetry_period_ms = 100U;
    values.analog_telemetry_period_ms = 500U;
    values.diagnostic_telemetry_period_ms = 1000U;
    values.analog_inputs.channel_count = 1U;
    values.analog_inputs.channels[0] =
        (AnalogInputChannelConfiguration)
    {
        .unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
        .adc_max_raw = 4095U,
        .gain_numerator = 3300U,
        .gain_denominator = 4095U,
        .offset = 0,
        .normal_min = 200,
        .normal_max = 3100,
        .confirmation_ms = 200U,
        .stale_timeout_ms = 100U
    };
    return values;
}

static RuntimeConfigurationPolicy HostPolicy(bool persistent_required)
{
    RuntimeConfigurationPolicy policy;

    memset(&policy, 0, sizeof(policy));
    policy.persistent_required = persistent_required;
    policy.defaults = HostValues();
    policy.analog_limits[0] = (RuntimeConfigurationAnalogLimits)
    {
        .expected_unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
        .expected_adc_max_raw = 4095U,
        .gain_numerator_min = 2640U,
        .gain_numerator_max = 3960U,
        .gain_denominator_min = 4095U,
        .gain_denominator_max = 4095U,
        .offset_min = -330,
        .offset_max = 330,
        .normal_min_min = 0,
        .normal_min_max = 1000,
        .normal_max_min = 2500,
        .normal_max_max = 3300,
        .confirmation_ms_min = 50U,
        .confirmation_ms_max = 1000U,
        .stale_timeout_ms_min = 50U,
        .stale_timeout_ms_max = 1000U
    };
    return policy;
}

static void HostSetLoadResult(PersistentConfigurationLoadResult result)
{
    host_load_result = result;
    host_payload_length = 0U;
    memset(host_payload, 0, sizeof(host_payload));
}

static void HostSetPayload(
    const RuntimeConfigurationValues *values,
    PersistentConfigurationLoadResult result
)
{
    memset(host_payload, 0, sizeof(host_payload));
    HOST_EXPECT(
        RuntimeConfiguration_Serialize(
            values,
            host_payload,
            sizeof(host_payload)
        )
    );
    host_payload_length = sizeof(host_payload);
    host_load_result = result;
}

PersistentConfigurationLoadResult PersistentConfiguration_Load(
    uint16_t expected_schema_version,
    uint8_t *payload,
    size_t payload_capacity,
    size_t *payload_length
)
{
    host_load_call_count++;
    HOST_EXPECT(
        expected_schema_version ==
            RUNTIME_CONFIGURATION_SCHEMA_VERSION
    );

    if ((host_load_result == PERSISTENT_CONFIGURATION_LOAD_LOADED) ||
        (host_load_result == PERSISTENT_CONFIGURATION_LOAD_RECOVERED))
    {
        if ((payload == NULL) ||
            (payload_length == NULL) ||
            (payload_capacity < host_payload_length))
        {
            return PERSISTENT_CONFIGURATION_LOAD_BUFFER_TOO_SMALL;
        }

        memcpy(payload, host_payload, host_payload_length);
        *payload_length = host_payload_length;
    }

    return host_load_result;
}

static RuntimeConfigurationSnapshot HostSnapshot(void)
{
    RuntimeConfigurationSnapshot snapshot;

    memset(&snapshot, 0, sizeof(snapshot));
    HOST_EXPECT(RuntimeConfiguration_GetSnapshot(&snapshot));
    return snapshot;
}

static bool HostValuesEqual(
    const RuntimeConfigurationValues *left,
    const RuntimeConfigurationValues *right
)
{
    if ((left->can_node_id != right->can_node_id) ||
        (left->modbus_unit_address != right->modbus_unit_address) ||
        (left->status_telemetry_period_ms !=
            right->status_telemetry_period_ms) ||
        (left->analog_telemetry_period_ms !=
            right->analog_telemetry_period_ms) ||
        (left->diagnostic_telemetry_period_ms !=
            right->diagnostic_telemetry_period_ms) ||
        (left->analog_inputs.channel_count !=
            right->analog_inputs.channel_count))
    {
        return false;
    }

    for (uint8_t channel = 0U;
         channel < ANALOG_INPUT_BANK_MAX_CHANNELS;
         channel++)
    {
        const AnalogInputChannelConfiguration *left_channel =
            &left->analog_inputs.channels[channel];
        const AnalogInputChannelConfiguration *right_channel =
            &right->analog_inputs.channels[channel];

        if ((left_channel->unit != right_channel->unit) ||
            (left_channel->adc_max_raw != right_channel->adc_max_raw) ||
            (left_channel->gain_numerator !=
                right_channel->gain_numerator) ||
            (left_channel->gain_denominator !=
                right_channel->gain_denominator) ||
            (left_channel->offset != right_channel->offset) ||
            (left_channel->normal_min != right_channel->normal_min) ||
            (left_channel->normal_max != right_channel->normal_max) ||
            (left_channel->confirmation_ms !=
                right_channel->confirmation_ms) ||
            (left_channel->stale_timeout_ms !=
                right_channel->stale_timeout_ms))
        {
            return false;
        }
    }

    return true;
}

static void TestExactWireLayoutAndPersistentSelection(void)
{
    static const uint8_t expected[RUNTIME_CONFIGURATION_PAYLOAD_LENGTH] =
    {
        0x52U, 0x43U, 0x46U, 0x47U, 0x01U, 0x00U, 0x54U, 0x00U,
        0x1FU, 0xF7U, 0x01U, 0x00U, 0x32U, 0x00U, 0x64U, 0x00U,
        0xF4U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0xFFU, 0x0FU,
        0xB8U, 0x0BU, 0x00U, 0x00U, 0xFFU, 0x0FU, 0x00U, 0x00U,
        0x85U, 0xFFU, 0xFFU, 0xFFU, 0xC8U, 0x00U, 0x00U, 0x00U,
        0xB8U, 0x0BU, 0x00U, 0x00U, 0x32U, 0x00U, 0x00U, 0x00U,
        0x64U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U
    };
    RuntimeConfigurationValues values = HostValues();
    RuntimeConfigurationPolicy policy = HostPolicy(false);
    RuntimeConfigurationSnapshot snapshot;
    uint8_t encoded[RUNTIME_CONFIGURATION_PAYLOAD_LENGTH];

    values.can_node_id = 31U;
    values.modbus_unit_address = 247U;
    values.status_telemetry_period_ms = 50U;
    values.analog_telemetry_period_ms = 100U;
    values.diagnostic_telemetry_period_ms = 500U;
    values.analog_inputs.channels[0].gain_numerator = 3000U;
    values.analog_inputs.channels[0].offset = -123;
    values.analog_inputs.channels[0].normal_max = 3000;
    values.analog_inputs.channels[0].confirmation_ms = 50U;

    memset(encoded, 0xA5, sizeof(encoded));
    HOST_EXPECT(
        RuntimeConfiguration_Serialize(
            &values,
            encoded,
            sizeof(encoded)
        )
    );
    HOST_EXPECT(memcmp(encoded, expected, sizeof(expected)) == 0);
    HOST_EXPECT(!RuntimeConfiguration_Serialize(NULL, encoded, sizeof(encoded)));
    HOST_EXPECT(!RuntimeConfiguration_Serialize(&values, NULL, sizeof(encoded)));
    HOST_EXPECT(!RuntimeConfiguration_Serialize(&values, encoded, 83U));

    HostSetPayload(&values, PERSISTENT_CONFIGURATION_LOAD_LOADED);
    HOST_EXPECT(RuntimeConfiguration_Init(&policy));
    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(!snapshot.degraded);
    HOST_EXPECT(snapshot.source == RUNTIME_CONFIGURATION_SOURCE_PERSISTENT);
    HOST_EXPECT(
        snapshot.last_result ==
            RUNTIME_CONFIGURATION_RESULT_PERSISTENT_LOADED
    );
    HOST_EXPECT(HostValuesEqual(&snapshot.values, &values));

    HostSetPayload(&values, PERSISTENT_CONFIGURATION_LOAD_RECOVERED);
    HOST_EXPECT(RuntimeConfiguration_Init(&policy));
    snapshot = HostSnapshot();
    HOST_EXPECT(
        snapshot.last_result ==
            RUNTIME_CONFIGURATION_RESULT_PERSISTENT_RECOVERED
    );
    HOST_EXPECT(snapshot.recovered_loads >= 1U);
}

static void TestOptionalAndRequiredFailurePolicy(void)
{
    static const PersistentConfigurationLoadResult failures[] =
    {
        PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND,
        PERSISTENT_CONFIGURATION_LOAD_NOT_READY,
        PERSISTENT_CONFIGURATION_LOAD_INVALID_ARGUMENT,
        PERSISTENT_CONFIGURATION_LOAD_SCHEMA_MISMATCH,
        PERSISTENT_CONFIGURATION_LOAD_CONFLICT,
        PERSISTENT_CONFIGURATION_LOAD_BUFFER_TOO_SMALL,
        PERSISTENT_CONFIGURATION_LOAD_IO_ERROR
    };
    RuntimeConfigurationPolicy optional_policy = HostPolicy(false);
    RuntimeConfigurationPolicy required_policy = HostPolicy(true);

    for (size_t index = 0U;
         index < (sizeof(failures) / sizeof(failures[0]));
         index++)
    {
        RuntimeConfigurationSnapshot snapshot;

        HostSetLoadResult(failures[index]);
        HOST_EXPECT(RuntimeConfiguration_Init(&optional_policy));
        snapshot = HostSnapshot();
        HOST_EXPECT(snapshot.ready);
        HOST_EXPECT(snapshot.degraded);
        HOST_EXPECT(snapshot.source == RUNTIME_CONFIGURATION_SOURCE_DEFAULT);
        HOST_EXPECT(
            HostValuesEqual(&snapshot.values, &optional_policy.defaults)
        );

        HostSetLoadResult(failures[index]);
        HOST_EXPECT(!RuntimeConfiguration_Init(&required_policy));
        snapshot = HostSnapshot();
        HOST_EXPECT(!snapshot.ready);
        HOST_EXPECT(snapshot.values_available);
        HOST_EXPECT(snapshot.degraded);
        HOST_EXPECT(
            snapshot.last_result ==
                RUNTIME_CONFIGURATION_RESULT_REQUIRED_PERSISTENT_FAILURE
        );
        HOST_EXPECT(
            HostValuesEqual(&snapshot.values, &required_policy.defaults)
        );
    }
}

static void HostExpectPayloadAcceptance(
    const RuntimeConfigurationPolicy *policy,
    bool expected_acceptance
)
{
    RuntimeConfigurationSnapshot snapshot;
    const bool actual_acceptance = RuntimeConfiguration_Init(policy);

    host_boundary_case_count++;
    if (actual_acceptance != expected_acceptance)
    {
        (void)printf(
            "BOUNDARY CASE %lu expected=%u actual=%u\n",
            (unsigned long)host_boundary_case_count,
            expected_acceptance ? 1U : 0U,
            actual_acceptance ? 1U : 0U
        );
    }
    HOST_EXPECT(actual_acceptance == expected_acceptance);
    snapshot = HostSnapshot();

    if (expected_acceptance)
    {
        HOST_EXPECT(snapshot.ready);
        HOST_EXPECT(!snapshot.degraded);
    }
    else
    {
        HOST_EXPECT(!snapshot.ready);
        HOST_EXPECT(snapshot.degraded);
        HOST_EXPECT(
            snapshot.last_result ==
                RUNTIME_CONFIGURATION_RESULT_REQUIRED_PERSISTENT_FAILURE
        );
    }
}

static void TestFormatAndBoundaryValidation(void)
{
    static const size_t reserved_offsets[] = {11U, 18U, 19U, 21U, 53U};
    RuntimeConfigurationValues values = HostValues();
    RuntimeConfigurationPolicy policy = HostPolicy(true);

#define HOST_TEST_U8(offset, value, accepted) \
    do \
    { \
        HostSetPayload(&values, PERSISTENT_CONFIGURATION_LOAD_LOADED); \
        host_payload[(offset)] = (uint8_t)(value); \
        HostExpectPayloadAcceptance(&policy, (accepted)); \
    } while (false)

#define HOST_TEST_U16(offset, value, accepted) \
    do \
    { \
        HostSetPayload(&values, PERSISTENT_CONFIGURATION_LOAD_LOADED); \
        HostWriteU16(&host_payload[(offset)], (uint16_t)(value)); \
        HostExpectPayloadAcceptance(&policy, (accepted)); \
    } while (false)

#define HOST_TEST_U32(offset, value, accepted) \
    do \
    { \
        HostSetPayload(&values, PERSISTENT_CONFIGURATION_LOAD_LOADED); \
        HostWriteU32(&host_payload[(offset)], (uint32_t)(value)); \
        HostExpectPayloadAcceptance(&policy, (accepted)); \
    } while (false)

    HOST_TEST_U32(0U, 0x47464351UL, false);
    HOST_TEST_U16(4U, 0U, false);
    HOST_TEST_U16(6U, 83U, false);
    for (size_t index = 0U;
         index < (sizeof(reserved_offsets) / sizeof(reserved_offsets[0]));
         index++)
    {
        HOST_TEST_U8(reserved_offsets[index], 1U, false);
    }
    HostSetPayload(&values, PERSISTENT_CONFIGURATION_LOAD_LOADED);
    host_payload_length--;
    HostExpectPayloadAcceptance(&policy, false);

    HOST_TEST_U8(8U, 0U, false);
    HOST_TEST_U8(8U, 1U, true);
    HOST_TEST_U8(8U, 31U, true);
    HOST_TEST_U8(8U, 32U, false);
    HOST_TEST_U8(9U, 0U, false);
    HOST_TEST_U8(9U, 1U, true);
    HOST_TEST_U8(9U, 247U, true);
    HOST_TEST_U8(9U, 248U, false);
    HOST_TEST_U8(10U, 0U, false);
    HOST_TEST_U8(10U, 1U, true);
    HOST_TEST_U8(10U, 2U, false);

    HOST_TEST_U16(12U, 49U, false);
    HOST_TEST_U16(12U, 50U, true);
    HOST_TEST_U16(12U, 1000U, true);
    HOST_TEST_U16(12U, 1001U, false);
    HOST_TEST_U16(14U, 99U, false);
    HOST_TEST_U16(14U, 100U, true);
    HOST_TEST_U16(14U, 5000U, true);
    HOST_TEST_U16(14U, 5001U, false);
    HOST_TEST_U16(16U, 499U, false);
    HOST_TEST_U16(16U, 500U, true);
    HOST_TEST_U16(16U, 10000U, true);
    HOST_TEST_U16(16U, 10001U, false);

    HOST_TEST_U8(20U, ANALOG_INPUT_UNIT_MILLIVOLTS, true);
    HOST_TEST_U8(20U, ANALOG_INPUT_UNIT_MICROAMPS, false);
    HOST_TEST_U16(22U, 4094U, false);
    HOST_TEST_U16(22U, 4095U, true);
    HOST_TEST_U16(22U, 4096U, false);
    HOST_TEST_U32(24U, 2639U, false);
    HOST_TEST_U32(24U, 2640U, true);
    HOST_TEST_U32(24U, 3960U, true);
    HOST_TEST_U32(24U, 3961U, false);
    HOST_TEST_U32(28U, 4094U, false);
    HOST_TEST_U32(28U, 4095U, true);
    HOST_TEST_U32(28U, 4096U, false);
    HOST_TEST_U32(32U, (uint32_t)-331, false);
    HOST_TEST_U32(32U, (uint32_t)-330, true);
    HOST_TEST_U32(32U, 330U, true);
    HOST_TEST_U32(32U, 331U, false);
    HOST_TEST_U32(36U, (uint32_t)-1, false);
    HOST_TEST_U32(36U, 0U, true);
    HOST_TEST_U32(36U, 1000U, true);
    HOST_TEST_U32(36U, 1001U, false);
    HOST_TEST_U32(40U, 2499U, false);
    HOST_TEST_U32(40U, 2500U, true);
    HOST_TEST_U32(40U, 3300U, true);
    HOST_TEST_U32(40U, 3301U, false);
    HOST_TEST_U32(44U, 49U, false);
    HOST_TEST_U32(44U, 50U, true);
    HOST_TEST_U32(44U, 1000U, true);
    HOST_TEST_U32(44U, 1001U, false);
    HOST_TEST_U32(48U, 49U, false);
    HOST_TEST_U32(48U, 50U, true);
    HOST_TEST_U32(48U, 1000U, true);
    HOST_TEST_U32(48U, 1001U, false);

    HOST_TEST_U8(52U, 1U, false);

#undef HOST_TEST_U8
#undef HOST_TEST_U16
#undef HOST_TEST_U32
}

static void TestInvalidPolicyAndCounterSaturation(void)
{
    RuntimeConfigurationPolicy invalid_policy = HostPolicy(false);
    RuntimeConfigurationPolicy valid_policy = HostPolicy(false);
    RuntimeConfigurationSnapshot snapshot;
    RuntimeConfigurationValues values;

    invalid_policy.defaults.can_node_id = 0U;
    for (uint8_t attempt = 0U; attempt < 4U; attempt++)
    {
        HOST_EXPECT(!RuntimeConfiguration_Init(&invalid_policy));
    }

    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.initialization_attempts == 2U);
    HOST_EXPECT(snapshot.invalid_policy_failures == 2U);
    HOST_EXPECT(!snapshot.initialized);
    HOST_EXPECT(!RuntimeConfiguration_GetValues(&values));
    HOST_EXPECT(!RuntimeConfiguration_GetValues(NULL));
    HOST_EXPECT(!RuntimeConfiguration_GetSnapshot(NULL));

    for (uint8_t attempt = 0U; attempt < 4U; attempt++)
    {
        HostSetLoadResult(PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND);
        HOST_EXPECT(RuntimeConfiguration_Init(&valid_policy));
    }

    snapshot = HostSnapshot();
    HOST_EXPECT(snapshot.initialization_attempts == 2U);
    HOST_EXPECT(snapshot.load_attempts == 2U);
    HOST_EXPECT(snapshot.default_fallbacks == 2U);
}

static void TestCanAddressing(void)
{
    HOST_EXPECT(CanAddressing_Init(1U));
    HOST_EXPECT(CanAddressing_GetNodeId() == 1U);
    HOST_EXPECT(CanAddressing_GetRequestId() == 0x201U);
    HOST_EXPECT(CanAddressing_GetResponseId() == 0x221U);
    HOST_EXPECT(CanAddressing_GetStatusId() == 0x241U);
    HOST_EXPECT(CanAddressing_GetAnalogId() == 0x261U);
    HOST_EXPECT(CanAddressing_GetFaultEventId() == 0x281U);
    HOST_EXPECT(CanAddressing_GetDiagnosticId() == 0x2A1U);
    HOST_EXPECT(CanAddressing_GetUpdateControlRequestId() == 0x301U);
    HOST_EXPECT(CanAddressing_GetUpdateDataRequestId() == 0x321U);
    HOST_EXPECT(CanAddressing_GetUpdateResponseId() == 0x341U);

    HOST_EXPECT(CanAddressing_Init(31U));
    HOST_EXPECT(CanAddressing_GetNodeId() == 31U);
    HOST_EXPECT(CanAddressing_GetRequestId() == 0x21FU);
    HOST_EXPECT(CanAddressing_GetResponseId() == 0x23FU);
    HOST_EXPECT(CanAddressing_GetStatusId() == 0x25FU);
    HOST_EXPECT(CanAddressing_GetAnalogId() == 0x27FU);
    HOST_EXPECT(CanAddressing_GetFaultEventId() == 0x29FU);
    HOST_EXPECT(CanAddressing_GetDiagnosticId() == 0x2BFU);
    HOST_EXPECT(CanAddressing_GetUpdateControlRequestId() == 0x31FU);
    HOST_EXPECT(CanAddressing_GetUpdateDataRequestId() == 0x33FU);
    HOST_EXPECT(CanAddressing_GetUpdateResponseId() == 0x35FU);

    HOST_EXPECT(!CanAddressing_Init(0U));
    HOST_EXPECT(!CanAddressing_Init(32U));
    HOST_EXPECT(CanAddressing_GetNodeId() == 31U);
    HOST_EXPECT(CAN_PROTOCOL_VERSION == 0x10U);
    HOST_EXPECT(CAN_UPDATE_PROTOCOL_VERSION == 0x10U);
}

int main(void)
{
    HostSetLoadResult(PERSISTENT_CONFIGURATION_LOAD_NOT_FOUND);
    TestExactWireLayoutAndPersistentSelection();
    TestOptionalAndRequiredFailurePolicy();
    TestFormatAndBoundaryValidation();
    TestInvalidPolicyAndCounterSaturation();
    TestCanAddressing();

    (void)printf(
        "runtime_configuration_host_test: assertions=%lu failures=%lu "
        "load_calls=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count,
        (unsigned long)host_load_call_count
    );

    return (host_failure_count == 0U) ? 0 : 1;
}
