/**
 * @file digital_output_bank.c
 * @brief Implements bounded transactional digital output control.
 */

#include "digital_output_bank.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef DIGITAL_OUTPUT_BANK_TEST_COUNTER_MAX
#define DIGITAL_OUTPUT_BANK_COUNTER_MAX \
    DIGITAL_OUTPUT_BANK_TEST_COUNTER_MAX
#else
#define DIGITAL_OUTPUT_BANK_COUNTER_MAX UINT32_MAX
#endif

static DigitalOutputBankConfiguration output_configuration;
static DigitalOutputBankSnapshot output_snapshot;
static bool commanded[DIGITAL_OUTPUT_BANK_MAX_CHANNELS];

_Static_assert(
    DIGITAL_OUTPUT_BANK_MAX_CHANNELS <= UINT8_MAX,
    "Digital output channel count must fit in uint8_t"
);

/**
 * @brief Increments a diagnostic counter without wrapping.
 */
static void DigitalOutputBank_IncrementCounter(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter < DIGITAL_OUTPUT_BANK_COUNTER_MAX))
    {
        (*counter)++;
    }
}

/**
 * @brief Validates the fixed bank configuration.
 */
static bool DigitalOutputBank_IsConfigurationValid(
    const DigitalOutputBankConfiguration *configuration
)
{
    return
        (configuration != NULL) &&
        (configuration->write_channel != NULL) &&
        (configuration->channel_count > 0U) &&
        (configuration->channel_count <=
         DIGITAL_OUTPUT_BANK_MAX_CHANNELS);
}

/**
 * @brief Reports whether any configured channel has the selected state.
 */
static bool DigitalOutputBank_AnyState(
    const bool states[DIGITAL_OUTPUT_BANK_MAX_CHANNELS]
)
{
    uint8_t channel;

    for (channel = 0U;
         channel < output_snapshot.channel_count;
         channel++)
    {
        if (states[channel])
        {
            return true;
        }
    }

    return false;
}

/**
 * @brief Reports whether all software and commanded output state is safe.
 */
static bool DigitalOutputBank_IsSafeState(void)
{
    return
        !DigitalOutputBank_AnyState(
            output_snapshot.requested) &&
        !DigitalOutputBank_AnyState(
            output_snapshot.applied) &&
        !DigitalOutputBank_AnyState(commanded) &&
        !output_snapshot.driver_enabled;
}

/**
 * @brief Publishes one applied transition and updates its counter.
 */
static void DigitalOutputBank_PublishApplied(
    uint8_t channel,
    bool active
)
{
    if (output_snapshot.applied[channel] == active)
    {
        return;
    }

    output_snapshot.applied[channel] = active;

    if (active)
    {
        DigitalOutputBank_IncrementCounter(
            &output_snapshot.activation_count[channel]
        );
    }
    else
    {
        DigitalOutputBank_IncrementCounter(
            &output_snapshot.deactivation_count[channel]
        );
    }
}

/**
 * @brief Writes one channel and records every failed physical attempt.
 */
static bool DigitalOutputBank_WriteChannel(
    uint8_t channel,
    bool active
)
{
    if (!output_configuration.write_channel(
            output_configuration.context,
            channel,
            active))
    {
        DigitalOutputBank_IncrementCounter(
            &output_snapshot.write_failure_count[channel]
        );
        return false;
    }

    commanded[channel] = active;
    return true;
}

/**
 * @brief Commands the optional common driver enable.
 */
static bool DigitalOutputBank_SetDriverEnabled(
    bool enabled,
    bool force_callback
)
{
    uint8_t channel;

    if (output_configuration.set_driver_enabled == NULL)
    {
        return true;
    }

    if (!force_callback &&
        (output_snapshot.driver_enabled == enabled))
    {
        return true;
    }

    if (!output_configuration.set_driver_enabled(
            output_configuration.context,
            enabled))
    {
        DigitalOutputBank_IncrementCounter(
            &output_snapshot.driver_enable_failure_count
        );
        return false;
    }

    output_snapshot.driver_enabled = enabled;

    if (!enabled)
    {
        for (channel = 0U;
             channel < output_snapshot.channel_count;
             channel++)
        {
            DigitalOutputBank_PublishApplied(
                channel,
                false
            );
        }
    }

    return true;
}

/**
 * @brief Converts an operational callback failure into a latched not-ready
 *        bank after attempting a complete safe-off rollback.
 */
static bool DigitalOutputBank_HandleOperationalFailure(
    DigitalOutputSafeOffReason reason
)
{
    (void)DigitalOutputBank_ForceSafeOff(reason);
    output_snapshot.ready = false;
    return false;
}

bool DigitalOutputBank_Init(
    const DigitalOutputBankConfiguration *configuration
)
{
    bool safe_off_succeeded;

    (void)memset(
        &output_configuration,
        0,
        sizeof(output_configuration)
    );
    (void)memset(
        &output_snapshot,
        0,
        sizeof(output_snapshot)
    );
    (void)memset(commanded, 0, sizeof(commanded));

    if (!DigitalOutputBank_IsConfigurationValid(
            configuration))
    {
        return false;
    }

    output_configuration = *configuration;
    output_snapshot.configured = true;
    output_snapshot.channel_count =
        configuration->channel_count;
    output_snapshot.driver_enable_supported =
        configuration->set_driver_enabled != NULL;
    output_snapshot.fault_monitor_supported =
        configuration->read_driver_fault != NULL;

    safe_off_succeeded =
        DigitalOutputBank_ForceSafeOff(
            DIGITAL_OUTPUT_SAFE_OFF_INITIALIZATION
        );

    output_snapshot.ready = safe_off_succeeded;
    return safe_off_succeeded;
}

bool DigitalOutputBank_SetRequested(
    uint8_t channel,
    bool active
)
{
    if (!output_snapshot.ready ||
        (channel >= output_snapshot.channel_count))
    {
        DigitalOutputBank_IncrementCounter(
            &output_snapshot.invalid_request_count
        );
        return false;
    }

    output_snapshot.requested[channel] = active;
    return true;
}

bool DigitalOutputBank_Process(bool outputs_permitted)
{
    uint8_t channel;
    bool any_requested;
    bool fault_active = false;

    if (!output_snapshot.configured ||
        !output_snapshot.ready)
    {
        return false;
    }

    if (output_snapshot.fault_monitor_supported)
    {
        if (!output_configuration.read_driver_fault(
                output_configuration.context,
                &fault_active))
        {
            output_snapshot.fault_sample_valid = false;
            DigitalOutputBank_IncrementCounter(
                &output_snapshot.fault_read_failure_count
            );

            if (!DigitalOutputBank_IsSafeState() ||
                (output_snapshot.last_safe_off_reason !=
                 DIGITAL_OUTPUT_SAFE_OFF_FAULT_READ_FAILURE))
            {
                (void)DigitalOutputBank_ForceSafeOff(
                    DIGITAL_OUTPUT_SAFE_OFF_FAULT_READ_FAILURE
                );
            }
            return false;
        }

        output_snapshot.fault_sample_valid = true;

        if (fault_active &&
            !output_snapshot.driver_fault_active)
        {
            DigitalOutputBank_IncrementCounter(
                &output_snapshot.driver_fault_count
            );
        }

        output_snapshot.driver_fault_active =
            fault_active;

        if (fault_active)
        {
            if (!DigitalOutputBank_IsSafeState() ||
                (output_snapshot.last_safe_off_reason !=
                 DIGITAL_OUTPUT_SAFE_OFF_DRIVER_FAULT))
            {
                (void)DigitalOutputBank_ForceSafeOff(
                    DIGITAL_OUTPUT_SAFE_OFF_DRIVER_FAULT
                );
            }
            return false;
        }
    }

    if (!outputs_permitted)
    {
        if (DigitalOutputBank_AnyState(
                output_snapshot.requested) ||
            DigitalOutputBank_AnyState(
                output_snapshot.applied) ||
            DigitalOutputBank_AnyState(commanded) ||
            output_snapshot.driver_enabled)
        {
            return DigitalOutputBank_ForceSafeOff(
                DIGITAL_OUTPUT_SAFE_OFF_NOT_PERMITTED
            );
        }

        return true;
    }

    any_requested = DigitalOutputBank_AnyState(
        output_snapshot.requested
    );

    if (!any_requested)
    {
        if (output_snapshot.driver_enabled)
        {
            if (!DigitalOutputBank_SetDriverEnabled(
                    false,
                    false))
            {
                return
                    DigitalOutputBank_HandleOperationalFailure(
                        DIGITAL_OUTPUT_SAFE_OFF_DRIVER_ENABLE_FAILURE
                    );
            }
        }

        for (channel = 0U;
             channel < output_snapshot.channel_count;
             channel++)
        {
            if (commanded[channel] &&
                !DigitalOutputBank_WriteChannel(
                    channel,
                    false))
            {
                return
                    DigitalOutputBank_HandleOperationalFailure(
                        DIGITAL_OUTPUT_SAFE_OFF_CHANNEL_WRITE_FAILURE
                    );
            }

            DigitalOutputBank_PublishApplied(
                channel,
                false
            );
        }

        return true;
    }

    for (channel = 0U;
         channel < output_snapshot.channel_count;
         channel++)
    {
        if ((commanded[channel] !=
             output_snapshot.requested[channel]) &&
            !DigitalOutputBank_WriteChannel(
                channel,
                output_snapshot.requested[channel]))
        {
            return
                DigitalOutputBank_HandleOperationalFailure(
                        DIGITAL_OUTPUT_SAFE_OFF_CHANNEL_WRITE_FAILURE
                    );
        }

        if (!output_snapshot.driver_enable_supported ||
            output_snapshot.driver_enabled)
        {
            DigitalOutputBank_PublishApplied(
                channel,
                output_snapshot.requested[channel]
            );
        }
    }

    if (output_snapshot.driver_enable_supported &&
        !output_snapshot.driver_enabled)
    {
        if (!DigitalOutputBank_SetDriverEnabled(
                true,
                false))
        {
            return
                DigitalOutputBank_HandleOperationalFailure(
                    DIGITAL_OUTPUT_SAFE_OFF_DRIVER_ENABLE_FAILURE
                );
        }
    }

    for (channel = 0U;
         channel < output_snapshot.channel_count;
         channel++)
    {
        DigitalOutputBank_PublishApplied(
            channel,
            output_snapshot.requested[channel]
        );
    }

    return true;
}

bool DigitalOutputBank_ForceSafeOff(
    DigitalOutputSafeOffReason reason
)
{
    uint8_t channel;
    bool success = true;

    if (!output_snapshot.configured)
    {
        return false;
    }

    if (!DigitalOutputBank_SetDriverEnabled(
            false,
            true))
    {
        success = false;
        output_snapshot.driver_enabled = false;
    }

    for (channel = 0U;
         channel < output_snapshot.channel_count;
         channel++)
    {
        output_snapshot.requested[channel] = false;

        if (!DigitalOutputBank_WriteChannel(
                channel,
                false))
        {
            success = false;
            commanded[channel] = false;
        }

        DigitalOutputBank_PublishApplied(
            channel,
            false
        );
    }

    output_snapshot.last_safe_off_reason = reason;
    DigitalOutputBank_IncrementCounter(
        &output_snapshot.safe_off_count
    );

    if (!success)
    {
        output_snapshot.ready = false;
    }

    return success;
}

bool DigitalOutputBank_IsReady(void)
{
    return output_snapshot.ready;
}

bool DigitalOutputBank_GetSnapshot(
    DigitalOutputBankSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = output_snapshot;
    return true;
}

const char *DigitalOutputBank_SafeOffReasonToString(
    DigitalOutputSafeOffReason reason
)
{
    switch (reason)
    {
        case DIGITAL_OUTPUT_SAFE_OFF_NONE:
            return "NONE";

        case DIGITAL_OUTPUT_SAFE_OFF_INITIALIZATION:
            return "INITIALIZATION";

        case DIGITAL_OUTPUT_SAFE_OFF_NOT_PERMITTED:
            return "NOT_PERMITTED";

        case DIGITAL_OUTPUT_SAFE_OFF_STOP_REQUEST:
            return "STOP_REQUEST";

        case DIGITAL_OUTPUT_SAFE_OFF_CRITICAL_FAULT:
            return "CRITICAL_FAULT";

        case DIGITAL_OUTPUT_SAFE_OFF_MAINTENANCE:
            return "MAINTENANCE";

        case DIGITAL_OUTPUT_SAFE_OFF_DRIVER_FAULT:
            return "DRIVER_FAULT";

        case DIGITAL_OUTPUT_SAFE_OFF_FAULT_READ_FAILURE:
            return "FAULT_READ_FAILURE";

        case DIGITAL_OUTPUT_SAFE_OFF_CHANNEL_WRITE_FAILURE:
            return "CHANNEL_WRITE_FAILURE";

        case DIGITAL_OUTPUT_SAFE_OFF_DRIVER_ENABLE_FAILURE:
            return "DRIVER_ENABLE_FAILURE";

        case DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT:
            return "EXPLICIT";

        default:
            return "UNKNOWN";
    }
}
