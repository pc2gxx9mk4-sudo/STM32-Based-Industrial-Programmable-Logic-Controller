/**
 * @file digital_output_bank.h
 * @brief Provides bounded fail-safe control for digital output channels.
 */

#ifndef DIGITAL_OUTPUT_BANK_H
#define DIGITAL_OUTPUT_BANK_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Maximum number of product digital outputs owned by the bank.
 */
#define DIGITAL_OUTPUT_BANK_MAX_CHANNELS  2U

/**
 * @brief Identifies the source of the latest explicit safe-off operation.
 */
typedef enum
{
    DIGITAL_OUTPUT_SAFE_OFF_NONE = 0,
    DIGITAL_OUTPUT_SAFE_OFF_INITIALIZATION,
    DIGITAL_OUTPUT_SAFE_OFF_NOT_PERMITTED,
    DIGITAL_OUTPUT_SAFE_OFF_STOP_REQUEST,
    DIGITAL_OUTPUT_SAFE_OFF_CRITICAL_FAULT,
    DIGITAL_OUTPUT_SAFE_OFF_MAINTENANCE,
    DIGITAL_OUTPUT_SAFE_OFF_DRIVER_FAULT,
    DIGITAL_OUTPUT_SAFE_OFF_FAULT_READ_FAILURE,
    DIGITAL_OUTPUT_SAFE_OFF_CHANNEL_WRITE_FAILURE,
    DIGITAL_OUTPUT_SAFE_OFF_DRIVER_ENABLE_FAILURE,
    DIGITAL_OUTPUT_SAFE_OFF_EXPLICIT
} DigitalOutputSafeOffReason;

/**
 * @brief Commands one board-specific output level.
 *
 * @param context Optional board-owned callback context.
 * @param channel Zero-based configured channel index.
 * @param active Requested physical driver-input state.
 * @return true when the command was accepted; otherwise false.
 */
typedef bool (*DigitalOutputWriteCallback)(
    void *context,
    uint8_t channel,
    bool active
);

/**
 * @brief Commands an optional board-specific global driver enable.
 *
 * @param context Optional board-owned callback context.
 * @param enabled true to enable the external driver; false to disable it.
 * @return true when the command was accepted; otherwise false.
 */
typedef bool (*DigitalOutputDriverEnableCallback)(
    void *context,
    bool enabled
);

/**
 * @brief Reads an optional board-specific latched driver fault.
 *
 * @param context Optional board-owned callback context.
 * @param fault_active Destination for the active-fault state.
 * @return true when a valid observation was obtained; otherwise false.
 */
typedef bool (*DigitalOutputDriverFaultCallback)(
    void *context,
    bool *fault_active
);

/**
 * @brief Fixed bank configuration copied during initialization.
 */
typedef struct
{
    uint8_t channel_count;
    DigitalOutputWriteCallback write_channel;
    DigitalOutputDriverEnableCallback set_driver_enabled;
    DigitalOutputDriverFaultCallback read_driver_fault;
    void *context;
} DigitalOutputBankConfiguration;

/**
 * @brief Read-only bounded diagnostic state for the output bank.
 */
typedef struct
{
    bool configured;
    bool ready;
    uint8_t channel_count;
    bool driver_enable_supported;
    bool driver_enabled;
    bool fault_monitor_supported;
    bool fault_sample_valid;
    bool driver_fault_active;

    bool requested[DIGITAL_OUTPUT_BANK_MAX_CHANNELS];
    bool applied[DIGITAL_OUTPUT_BANK_MAX_CHANNELS];

    uint32_t activation_count[DIGITAL_OUTPUT_BANK_MAX_CHANNELS];
    uint32_t deactivation_count[DIGITAL_OUTPUT_BANK_MAX_CHANNELS];
    uint32_t write_failure_count[DIGITAL_OUTPUT_BANK_MAX_CHANNELS];
    uint32_t invalid_request_count;
    uint32_t driver_enable_failure_count;
    uint32_t fault_read_failure_count;
    uint32_t driver_fault_count;
    uint32_t safe_off_count;
    DigitalOutputSafeOffReason last_safe_off_reason;
} DigitalOutputBankSnapshot;

/**
 * @brief Initializes the bank and synchronously commands every output safe.
 *
 * @param configuration Fixed callback and channel configuration.
 * @return true when every initialization safe-off operation succeeded;
 *         otherwise false.
 */
bool DigitalOutputBank_Init(
    const DigitalOutputBankConfiguration *configuration
);

/**
 * @brief Updates one requested state without writing hardware.
 *
 * @param channel Zero-based configured channel index.
 * @param active Requested application state.
 * @return true when the request was stored; otherwise false.
 */
bool DigitalOutputBank_SetRequested(
    uint8_t channel,
    bool active
);

/**
 * @brief Applies requested states when system policy permits output operation.
 *
 * @param outputs_permitted true only when system state and fault policy permit
 *                          actuation.
 * @return true when the bank remains safe and operational; otherwise false.
 */
bool DigitalOutputBank_Process(bool outputs_permitted);

/**
 * @brief Synchronously disables the driver and commands every channel off.
 *
 * Every configured callback is attempted even if an earlier operation fails.
 *
 * @param reason Source of the safe-off request.
 * @return true when every required physical safe-off command succeeded;
 *         otherwise false.
 */
bool DigitalOutputBank_ForceSafeOff(
    DigitalOutputSafeOffReason reason
);

/**
 * @brief Reports whether normal output application is permitted by the bank.
 *
 * @return true when initialization succeeded and no operation made the bank
 *         not ready; otherwise false.
 */
bool DigitalOutputBank_IsReady(void);

/**
 * @brief Copies the complete bounded diagnostic snapshot.
 *
 * @param snapshot Destination for the snapshot.
 * @return true when the destination is valid; otherwise false.
 */
bool DigitalOutputBank_GetSnapshot(
    DigitalOutputBankSnapshot *snapshot
);

/**
 * @brief Converts a safe-off reason to a stable diagnostic string.
 *
 * @param reason Reason value to convert.
 * @return Constant English diagnostic string.
 */
const char *DigitalOutputBank_SafeOffReasonToString(
    DigitalOutputSafeOffReason reason
);

#endif /* DIGITAL_OUTPUT_BANK_H */
