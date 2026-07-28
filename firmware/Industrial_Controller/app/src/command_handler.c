/**
 * @file command_handler.c
 * @brief Implements diagnostic console command processing.
 */

#include "command_handler.h"

#include "analog_monitor.h"
#include "application_trial_monitor.h"
#include "boot_metadata_store.h"
#include "boot_policy.h"
#include "can_loopback_diagnostic.h"
#include "can_protocol_diagnostic.h"
#include "can_service.h"
#include "can_telemetry.h"
#include "can_update_transport.h"
#include "digital_input_bank.h"
#include "digital_output_bank.h"
#include "fault_history.h"
#include "fault_manager.h"
#include "firmware_update_coordinator.h"
#include "fram_device.h"
#include "maintenance_authorization.h"
#include "modbus_application.h"
#include "modbus_rtu_server.h"
#include "nor_flash_device.h"
#include "output_control.h"
#include "persistent_configuration.h"
#include "persistent_fault_history.h"
#include "persistent_operating_counters.h"
#include "pwm_control.h"
#include "rs485_service.h"
#include "runtime_configuration.h"
#include "signed_image_verifier.h"
#include "storage_spi_bus.h"
#include "staged_image_storage.h"
#include "system_state_machine.h"
#include "tim.h"
#include "uart_console.h"
#include "watchdog_manager.h"

#include "stm32f4xx_hal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/**
 * @brief Maximum number of decimal digits accepted by the PWM command.
 *
 * Valid values are 0 through 100, requiring no more than three digits.
 */
#define PWM_COMMAND_MAX_DIGITS  3U

_Static_assert(
    PWM_CONTROL_CHANNEL_COUNT <= 8U,
    "UART PWM status format supports at most eight configured channels"
);

/**
 * @brief Last raw loopback result already reported through UART.
 */
static CanLoopbackResult last_reported_can_loopback_result =
    CAN_LOOPBACK_RESULT_NOT_RUN;

/**
 * @brief Last protocol diagnostic result already reported through UART.
 */
static CanProtocolDiagnosticResult
last_reported_can_protocol_diagnostic_result =
    CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN;

/**
 * @brief Indicates that the command handler is receiving a uNN PWM command.
 */
static bool pwm_value_entry_active = false;

/**
 * @brief Indicates that the current PWM command contains invalid input.
 */
static bool pwm_value_entry_invalid = false;

/**
 * @brief Number of decimal digits received for the current PWM command.
 */
static uint8_t pwm_value_digit_count = 0U;

/**
 * @brief Numeric value accumulated from the current PWM command.
 */
static uint16_t pwm_value_accumulator = 0U;

/**
 * @brief PWM channel targeted by manual UART duty commands.
 */
static PwmControlChannel selected_pwm_channel = 0U;

/**
 * @brief Formats an unsigned 64-bit value without long-long printf support.
 */
static bool CommandHandler_FormatU64(
    uint64_t value,
    char *output,
    size_t output_capacity
)
{
    char reverse_digits[20];
    size_t digit_count = 0U;

    if ((output == NULL) || (output_capacity == 0U))
    {
        return false;
    }

    do
    {
        reverse_digits[digit_count] =
            (char)('0' + (char)(value % 10ULL));
        digit_count++;
        value /= 10ULL;
    }
    while ((value != 0U) &&
           (digit_count < sizeof(reverse_digits)));

    if ((value != 0U) ||
        ((digit_count + 1U) > output_capacity))
    {
        output[0] = '\0';
        return false;
    }

    for (size_t index = 0U; index < digit_count; index++)
    {
        output[index] = reverse_digits[digit_count - index - 1U];
    }

    output[digit_count] = '\0';
    return true;
}

/**
 * @brief Prints the controller's current operating state.
 */
static void CommandHandler_PrintState(void)
{
    (void)UartConsole_Write("STATE: ");

    (void)UartConsole_Write(
        SystemStateMachine_StateToString(
            SystemStateMachine_GetState()
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Prints the currently active fault.
 */
static void CommandHandler_PrintFault(void)
{
    (void)UartConsole_Write("FAULT: ");

    (void)UartConsole_Write(
        FaultManager_FaultToString(
            FaultManager_GetActiveFault()
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Prints the supported diagnostic commands.
 */
static void CommandHandler_PrintHelp(void)
{
    (void)UartConsole_Write(
        "COMMANDS: "
        "r=run, "
        "s=standby, "
        "f=inject fault, "
        "c=clear fault, "
        "p=state, "
        "d=fault, "
        "?=help\r\n"
        "h=history, "
        "j=persistent fault journal, "
        "q=operating counters, "
        "x=clear history, "
        "w=watchdog reset, "
        "k=CAN raw loopback test, "
        "g=CAN protocol integration test, "
        "a=analog measurement, "
        "t=CAN telemetry status, "
        "m=RS-485/Modbus status, "
        "e=external storage status, "
        "i=digital inputs, "
        "o=digital outputs\r\n"
        "n=select next PWM channel, "
        "0/1/2/3/4=selected PWM 0/25/50/75/100%, "
        "u0..u100+Enter=arbitrary PWM duty, "
        "v=PWM status\r\n"
    );
}

/**
 * @brief Prints cached external-storage diagnostics without accessing media.
 */
static void CommandHandler_PrintStorageStatus(void)
{
    StorageSpiBusSnapshot bus_snapshot;
    FramDeviceSnapshot device_snapshot;
    NorFlashDeviceSnapshot nor_snapshot;
    StagedImageStorageSnapshot staged_snapshot;
    FirmwareUpdateCoordinatorSnapshot update_snapshot;
    CanUpdateTransportSnapshot can_update_snapshot;
    SignedImageVerifierSnapshot verifier_snapshot;
    BootMetadataStoreSnapshot boot_metadata_snapshot;
    ApplicationTrialMonitorSnapshot trial_monitor_snapshot;
    MaintenanceAuthorizationSnapshot maintenance_snapshot;
    PersistentConfigurationSnapshot configuration_snapshot;
    RuntimeConfigurationSnapshot runtime_configuration_snapshot;
    char output_line[512];
    int output_length;

    if (!StorageSpiBus_GetSnapshot(&bus_snapshot) ||
        !FramDevice_GetSnapshot(&device_snapshot) ||
        !NorFlashDevice_GetSnapshot(&nor_snapshot) ||
        !StagedImageStorage_GetSnapshot(&staged_snapshot) ||
        !FirmwareUpdateCoordinator_GetSnapshot(
            &update_snapshot) ||
        !CanUpdateTransport_GetSnapshot(
            &can_update_snapshot) ||
        !SignedImageVerifier_GetSnapshot(
            &verifier_snapshot) ||
        !BootMetadataStore_GetSnapshot(
            &boot_metadata_snapshot) ||
        !ApplicationTrialMonitor_GetSnapshot(
            &trial_monitor_snapshot) ||
        !MaintenanceAuthorization_GetSnapshot(
            &maintenance_snapshot) ||
        !PersistentConfiguration_GetSnapshot(
            &configuration_snapshot) ||
        !RuntimeConfiguration_GetSnapshot(
            &runtime_configuration_snapshot))
    {
        (void)UartConsole_Write(
            "STORAGE: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "STORAGE_SPI: ready=%s active=%s transaction=%s "
        "begin=%lu complete=%lu transfers=%lu bytes=%lu "
        "invalid=%lu nested=%lu hal_fail=%lu aborted=%lu\r\n",
        bus_snapshot.ready ? "YES" : "NO",
        StorageSpiBus_DeviceToString(
            bus_snapshot.active_device
        ),
        bus_snapshot.transaction_active ? "ACTIVE" : "IDLE",
        (unsigned long)bus_snapshot.begin_count,
        (unsigned long)bus_snapshot.completed_transaction_count,
        (unsigned long)bus_snapshot.transfer_count,
        (unsigned long)bus_snapshot.bytes_transferred,
        (unsigned long)bus_snapshot.invalid_argument_count,
        (unsigned long)bus_snapshot.nested_begin_count,
        (unsigned long)bus_snapshot.hal_failure_count,
        (unsigned long)bus_snapshot.aborted_transaction_count
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "STORAGE_SPI: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "RUNTIME_CONFIG: initialized=%s ready=%s required=%s degraded=%s "
        "source=%s result=%s load=%u node=%u unit=%u periods=%u/%u/%u "
        "analog_channels=%u loads=%lu/%lu recovered=%lu defaults=%lu "
        "validation=%lu required_fail=%lu policy_fail=%lu\r\n",
        runtime_configuration_snapshot.initialized ? "YES" : "NO",
        runtime_configuration_snapshot.ready ? "YES" : "NO",
        runtime_configuration_snapshot.persistent_required ? "YES" : "NO",
        runtime_configuration_snapshot.degraded ? "YES" : "NO",
        RuntimeConfiguration_SourceToString(
            runtime_configuration_snapshot.source),
        RuntimeConfiguration_ResultToString(
            runtime_configuration_snapshot.last_result),
        (unsigned int)runtime_configuration_snapshot.persistent_load_result,
        (unsigned int)runtime_configuration_snapshot.values.can_node_id,
        (unsigned int)runtime_configuration_snapshot.values.modbus_unit_address,
        (unsigned int)runtime_configuration_snapshot.values.status_telemetry_period_ms,
        (unsigned int)runtime_configuration_snapshot.values.analog_telemetry_period_ms,
        (unsigned int)runtime_configuration_snapshot.values.diagnostic_telemetry_period_ms,
        (unsigned int)runtime_configuration_snapshot.values.analog_inputs.channel_count,
        (unsigned long)runtime_configuration_snapshot.persistent_loads,
        (unsigned long)runtime_configuration_snapshot.load_attempts,
        (unsigned long)runtime_configuration_snapshot.recovered_loads,
        (unsigned long)runtime_configuration_snapshot.default_fallbacks,
        (unsigned long)runtime_configuration_snapshot.validation_failures,
        (unsigned long)runtime_configuration_snapshot.required_failures,
        (unsigned long)runtime_configuration_snapshot.invalid_policy_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write("RUNTIME_CONFIG: FORMAT ERROR\r\n");
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "MAINTENANCE: initialized=%s input=%s raw=%s debounced=%s "
        "inhibit=%s authorized=%s state=%s result=%s "
        "elapsed_ms=%lu/%lu/%lu requests=%lu safe_stop=%lu/%lu "
        "authorizations=%lu revocations=%lu timeouts=%lu sessions=%lu "
        "invalid=%lu\r\n",
        maintenance_snapshot.initialized ? "YES" : "NO",
        maintenance_snapshot.input_available ? "AVAILABLE" : "UNAVAILABLE",
        maintenance_snapshot.raw_service_request ? "ASSERTED" : "INACTIVE",
        maintenance_snapshot.debounced_service_request ? "YES" : "NO",
        maintenance_snapshot.run_inhibited ? "YES" : "NO",
        maintenance_snapshot.authorized ? "YES" : "NO",
        MaintenanceAuthorization_StateToString(
            maintenance_snapshot.state),
        MaintenanceAuthorization_ResultToString(
            maintenance_snapshot.last_result),
        (unsigned long)maintenance_snapshot.debounce_elapsed_ms,
        (unsigned long)maintenance_snapshot.qualification_elapsed_ms,
        (unsigned long)maintenance_snapshot.authorization_elapsed_ms,
        (unsigned long)maintenance_snapshot.assertion_count,
        (unsigned long)maintenance_snapshot.safe_stop_request_count,
        (unsigned long)maintenance_snapshot.safe_stop_failure_count,
        (unsigned long)maintenance_snapshot.authorization_count,
        (unsigned long)maintenance_snapshot.revocation_count,
        (unsigned long)maintenance_snapshot.timeout_count,
        (unsigned long)maintenance_snapshot.session_completion_count,
        (unsigned long)maintenance_snapshot.invalid_sample_count
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "MAINTENANCE: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "APPLICATION_TRIAL: initialized=%s enabled=%s tracking=%s "
        "state=%s result=%s health_ms=%lu process=%lu healthy=%lu "
        "unhealthy=%lu resets=%lu confirmations=%lu/%lu "
        "store_fail=%lu profile=%s\r\n",
        trial_monitor_snapshot.initialized ? "YES" : "NO",
        trial_monitor_snapshot.enabled ? "YES" : "NO",
        trial_monitor_snapshot.health_tracking ? "YES" : "NO",
        ApplicationTrialMonitor_StateToString(
            trial_monitor_snapshot.state
        ),
        ApplicationTrialMonitor_ResultToString(
            trial_monitor_snapshot.last_result
        ),
        (unsigned long)trial_monitor_snapshot.last_healthy_duration_ms,
        (unsigned long)trial_monitor_snapshot.process_calls,
        (unsigned long)trial_monitor_snapshot.healthy_samples,
        (unsigned long)trial_monitor_snapshot.unhealthy_samples,
        (unsigned long)trial_monitor_snapshot.health_resets,
        (unsigned long)trial_monitor_snapshot.successful_confirmations,
        (unsigned long)trial_monitor_snapshot.confirmation_attempts,
        (unsigned long)trial_monitor_snapshot.store_failures,
#if INDUSTRIAL_RELOCATED_APPLICATION
        "RELOCATED"
#else
        "DIRECT_DISABLED"
#endif
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "APPLICATION_TRIAL: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "BOOT_METADATA: initialized=%s ready=%s record=%s "
        "recovered=%s conflict=%s state=%s result=%s "
        "index=%u generation=%lu loads=%lu/%lu stores=%lu/%lu "
        "io=%lu/%lu bytes=%lu/%lu valid=%lu empty=%lu "
        "uncommitted=%lu format=%lu semantic=%lu crc=%lu "
        "io_fail=%lu verify_fail=%lu\r\n",
        boot_metadata_snapshot.initialized ? "YES" : "NO",
        boot_metadata_snapshot.ready ? "YES" : "NO",
        boot_metadata_snapshot.has_record ? "YES" : "NO",
        boot_metadata_snapshot.recovered ? "YES" : "NO",
        boot_metadata_snapshot.generation_conflict ? "YES" : "NO",
        BootPolicy_StateToString(boot_metadata_snapshot.active_state),
        BootMetadataStore_ResultToString(
            boot_metadata_snapshot.last_result
        ),
        (unsigned int)boot_metadata_snapshot.active_record_index,
        (unsigned long)boot_metadata_snapshot.active_generation,
        (unsigned long)boot_metadata_snapshot.successful_loads,
        (unsigned long)boot_metadata_snapshot.load_attempts,
        (unsigned long)boot_metadata_snapshot.successful_stores,
        (unsigned long)boot_metadata_snapshot.store_attempts,
        (unsigned long)boot_metadata_snapshot.read_operations,
        (unsigned long)boot_metadata_snapshot.write_operations,
        (unsigned long)boot_metadata_snapshot.bytes_read,
        (unsigned long)boot_metadata_snapshot.bytes_written,
        (unsigned long)boot_metadata_snapshot.valid_records,
        (unsigned long)boot_metadata_snapshot.empty_records,
        (unsigned long)boot_metadata_snapshot.uncommitted_records,
        (unsigned long)boot_metadata_snapshot.format_failures,
        (unsigned long)boot_metadata_snapshot.semantic_failures,
        (unsigned long)boot_metadata_snapshot.crc_failures,
        (unsigned long)boot_metadata_snapshot.io_failures,
        (unsigned long)boot_metadata_snapshot.verification_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "BOOT_METADATA: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "CAN_UPDATE: initialized=%s ready=%s state=%s result=%s "
        "session=%s client=%u token=%u slot=%u descriptor=%u/114 "
        "image=%lu/%lu page=%u next=%lu/%lu queue=%u "
        "requests=%lu/%lu accepted=%lu/%lu duplicates=%lu "
        "conflicts=%lu drops=%lu tx=%lu/%lu/%lu observed=%lu\r\n",
        can_update_snapshot.initialized ? "YES" : "NO",
        can_update_snapshot.ready ? "YES" : "NO",
        CanUpdateTransport_StateToString(can_update_snapshot.state),
        CanUpdateTransport_ResultToString(
            can_update_snapshot.last_result),
        can_update_snapshot.session_active ? "ACTIVE" : "NONE",
        (unsigned int)can_update_snapshot.client_id,
        (unsigned int)can_update_snapshot.session_token,
        (unsigned int)can_update_snapshot.target_slot,
        (unsigned int)can_update_snapshot.descriptor_bytes_received,
        (unsigned long)can_update_snapshot.image_bytes_received,
        (unsigned long)can_update_snapshot.expected_image_length,
        (unsigned int)can_update_snapshot.page_buffer_length,
        (unsigned long)can_update_snapshot.next_descriptor_block,
        (unsigned long)can_update_snapshot.next_image_block,
        (unsigned int)can_update_snapshot.response_queue_depth,
        (unsigned long)can_update_snapshot.control_requests,
        (unsigned long)can_update_snapshot.data_requests,
        (unsigned long)can_update_snapshot.accepted_control_requests,
        (unsigned long)can_update_snapshot.accepted_data_blocks,
        (unsigned long)can_update_snapshot.duplicate_replays,
        (unsigned long)can_update_snapshot.duplicate_conflicts,
        (unsigned long)can_update_snapshot.queue_full_drops,
        (unsigned long)can_update_snapshot.transmit_attempts,
        (unsigned long)can_update_snapshot.successful_transmissions,
        (unsigned long)can_update_snapshot.failed_transmit_attempts,
        (unsigned long)can_update_snapshot.observed_loopback_responses
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_UPDATE: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "FIRMWARE_UPDATE: initialized=%s ready=%s authorized=%s "
        "state=%s result=%s session=%s client=%u token=%u slot=%s "
        "progress=%lu/%lu timeout_ms=%lu opens=%lu/%lu "
        "writes=%lu/%lu finalize=%lu/%lu abort=%lu/%lu "
        "timeouts=%lu auth_lost=%lu storage_fail=%lu internal=%lu\r\n",
        update_snapshot.initialized ? "YES" : "NO",
        update_snapshot.ready ? "YES" : "NO",
        update_snapshot.authorized_now ? "YES" : "NO",
        FirmwareUpdateCoordinator_StateToString(
            update_snapshot.state),
        FirmwareUpdateCoordinator_ResultToString(
            update_snapshot.last_result),
        update_snapshot.session_active ? "ACTIVE" : "NONE",
        (unsigned int)update_snapshot.client_id,
        (unsigned int)update_snapshot.session_token,
        StagedImageStorage_SlotToString(
            update_snapshot.target_slot),
        (unsigned long)update_snapshot.received_length,
        (unsigned long)update_snapshot.expected_length,
        (unsigned long)update_snapshot.inactivity_timeout_ms,
        (unsigned long)update_snapshot.accepted_opens,
        (unsigned long)update_snapshot.open_requests,
        (unsigned long)update_snapshot.accepted_writes,
        (unsigned long)update_snapshot.write_requests,
        (unsigned long)update_snapshot.accepted_finalizations,
        (unsigned long)update_snapshot.finalize_requests,
        (unsigned long)update_snapshot.accepted_aborts,
        (unsigned long)update_snapshot.abort_requests,
        (unsigned long)update_snapshot.timeout_count,
        (unsigned long)update_snapshot.authorization_loss_count,
        (unsigned long)update_snapshot.storage_failure_count,
        (unsigned long)update_snapshot.internal_error_count
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "FIRMWARE_UPDATE: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "IMAGE_VERIFY: initialized=%s ready=%s state=%s result=%s "
        "keys=%u slot=%s generation=%lu version=%lu target=0x%08lX "
        "algorithm=%u key=%u signature=%s content=%s "
        "progress=%lu/%lu reads=%lu/%lu bytes=%lu "
        "authentic=%lu signature_fail=%lu crc_fail=%lu sha_fail=%lu "
        "media_fail=%lu storage_change=%lu lease=%s\r\n",
        verifier_snapshot.initialized ? "YES" : "NO",
        verifier_snapshot.ready ? "YES" : "NO",
        SignedImageVerifier_StateToString(verifier_snapshot.state),
        SignedImageVerifier_ResultToString(
            verifier_snapshot.last_result
        ),
        (unsigned int)verifier_snapshot.trusted_key_count,
        StagedImageStorage_SlotToString(verifier_snapshot.slot),
        (unsigned long)verifier_snapshot.generation,
        (unsigned long)verifier_snapshot.firmware_version,
        (unsigned long)verifier_snapshot.expected_target_id,
        (unsigned int)verifier_snapshot.algorithm,
        (unsigned int)verifier_snapshot.key_id,
        verifier_snapshot.signature_valid ? "VALID" : "NO",
        verifier_snapshot.content_valid ? "VALID" : "NO",
        (unsigned long)verifier_snapshot.image_offset,
        (unsigned long)verifier_snapshot.image_length,
        (unsigned long)verifier_snapshot.successful_reads,
        (unsigned long)verifier_snapshot.read_attempts,
        (unsigned long)verifier_snapshot.bytes_hashed,
        (unsigned long)verifier_snapshot.authentic_images,
        (unsigned long)verifier_snapshot.signature_failures,
        (unsigned long)verifier_snapshot.crc_failures,
        (unsigned long)verifier_snapshot.sha_failures,
        (unsigned long)verifier_snapshot.media_failures,
        (unsigned long)verifier_snapshot.storage_change_failures,
        verifier_snapshot.read_lease_held ? "HELD" : "NONE"
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "IMAGE_VERIFY: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "STAGED_IMAGE: initialized=%s ready=%s conflict=%u "
        "phase=%s result=%s target=%s newest=%s generation=%lu/%lu "
        "progress=%lu/%lu erase=0x%06lX..0x%06lX "
        "valid=%lu empty=%lu uncommitted=%lu format=%lu semantic=%lu "
        "metadata_crc=%lu media_fail=%lu\r\n",
        staged_snapshot.initialized ? "YES" : "NO",
        staged_snapshot.ready ? "YES" : "NO",
        staged_snapshot.recovery_conflict ? 1U : 0U,
        StagedImageStorage_PhaseToString(staged_snapshot.phase),
        StagedImageStorage_ResultToString(
            staged_snapshot.last_result
        ),
        StagedImageStorage_SlotToString(
            staged_snapshot.target_slot
        ),
        StagedImageStorage_SlotToString(
            staged_snapshot.newest_slot
        ),
        (unsigned long)staged_snapshot.newest_generation,
        (unsigned long)staged_snapshot.next_generation,
        (unsigned long)staged_snapshot.received_length,
        (unsigned long)staged_snapshot.expected_length,
        (unsigned long)staged_snapshot.next_erase_address,
        (unsigned long)staged_snapshot.erase_end_address,
        (unsigned long)staged_snapshot.valid_manifest_count,
        (unsigned long)staged_snapshot.empty_manifest_count,
        (unsigned long)staged_snapshot.uncommitted_manifest_count,
        (unsigned long)staged_snapshot.format_failures,
        (unsigned long)staged_snapshot.semantic_failures,
        (unsigned long)staged_snapshot.metadata_crc_failures,
        (unsigned long)staged_snapshot.media_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "STAGED_IMAGE: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "SPI_NOR: initialized=%s ready=%s id=%02X-%02X-%02X "
        "status1=0x%02X status2=0x%02X operation=%s phase=%s "
        "result=%s address=0x%06lX length=%u "
        "requests=%lu/%lu commands=%lu/%lu/%lu "
        "success=%lu/%lu timeout=%lu verify_fail=%lu "
        "transport_fail=%lu\r\n",
        nor_snapshot.initialized ? "YES" : "NO",
        nor_snapshot.ready ? "YES" : "NO",
        (unsigned int)nor_snapshot.device_id[0],
        (unsigned int)nor_snapshot.device_id[1],
        (unsigned int)nor_snapshot.device_id[2],
        (unsigned int)nor_snapshot.status_register_1,
        (unsigned int)nor_snapshot.status_register_2,
        NorFlashDevice_OperationToString(
            nor_snapshot.operation
        ),
        NorFlashDevice_PhaseToString(nor_snapshot.phase),
        NorFlashDevice_ResultToString(
            nor_snapshot.last_result
        ),
        (unsigned long)nor_snapshot.operation_address,
        (unsigned int)nor_snapshot.operation_length,
        (unsigned long)nor_snapshot.page_program_requests,
        (unsigned long)nor_snapshot.sector_erase_requests,
        (unsigned long)nor_snapshot.write_enable_command_count,
        (unsigned long)nor_snapshot.page_program_command_count,
        (unsigned long)nor_snapshot.sector_erase_command_count,
        (unsigned long)nor_snapshot.successful_page_programs,
        (unsigned long)nor_snapshot.successful_sector_erases,
        (unsigned long)nor_snapshot.timeout_failures,
        (unsigned long)nor_snapshot.verification_failures,
        (unsigned long)nor_snapshot.transport_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "SPI_NOR: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "FRAM: initialized=%s ready=%s model=%s "
        "id=%02X-%02X-%02X-%02X-%02X-%02X-%02X-%02X-%02X "
        "status=0x%02X reads=%lu writes=%lu "
        "identity_fail=%lu status_fail=%lu bounds_fail=%lu "
        "transport_fail=%lu write_enable_fail=%lu\r\n",
        device_snapshot.initialized ? "YES" : "NO",
        device_snapshot.ready ? "YES" : "NO",
        FramDevice_ModelToString(device_snapshot.model),
        (unsigned int)device_snapshot.device_id[0],
        (unsigned int)device_snapshot.device_id[1],
        (unsigned int)device_snapshot.device_id[2],
        (unsigned int)device_snapshot.device_id[3],
        (unsigned int)device_snapshot.device_id[4],
        (unsigned int)device_snapshot.device_id[5],
        (unsigned int)device_snapshot.device_id[6],
        (unsigned int)device_snapshot.device_id[7],
        (unsigned int)device_snapshot.device_id[8],
        (unsigned int)device_snapshot.status_register,
        (unsigned long)device_snapshot.successful_reads,
        (unsigned long)device_snapshot.successful_writes,
        (unsigned long)device_snapshot.identity_failures,
        (unsigned long)device_snapshot.status_failures,
        (unsigned long)device_snapshot.bounds_failures,
        (unsigned long)device_snapshot.transport_failures,
        (unsigned long)device_snapshot.write_enable_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "FRAM: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "PERSISTENT_CONFIG: ready=%s slot_a=%s slot_b=%s "
        "active=%s generation=%lu schema=%u length=%u "
        "loads=%lu/%lu stores=%lu/%lu recovery=%lu "
        "format_fail=%lu crc_fail=%lu io_fail=%lu "
        "verify_fail=%lu\r\n",
        configuration_snapshot.ready ? "YES" : "NO",
        configuration_snapshot.slot_a_valid ? "VALID" : "INVALID",
        configuration_snapshot.slot_b_valid ? "VALID" : "INVALID",
        PersistentConfiguration_SlotToString(
            configuration_snapshot.active_slot
        ),
        (unsigned long)configuration_snapshot.active_generation,
        (unsigned int)configuration_snapshot.active_schema_version,
        (unsigned int)configuration_snapshot.active_payload_length,
        (unsigned long)configuration_snapshot.successful_loads,
        (unsigned long)configuration_snapshot.load_attempts,
        (unsigned long)configuration_snapshot.successful_stores,
        (unsigned long)configuration_snapshot.store_attempts,
        (unsigned long)configuration_snapshot.recovery_loads,
        (unsigned long)configuration_snapshot.format_failures,
        (unsigned long)configuration_snapshot.crc_failures,
        (unsigned long)configuration_snapshot.io_failures,
        (unsigned long)configuration_snapshot.verification_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "PERSISTENT_CONFIG: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Prints read-only RS-485 and Modbus diagnostics.
 */
static void CommandHandler_PrintModbusStatus(void)
{
    Rs485ServiceDiagnostics service_diagnostics;
    ModbusRtuServerSnapshot server_snapshot;
    char output_line[320];
    int output_length;

    if (!Rs485Service_GetDiagnostics(
            &service_diagnostics) ||
        !ModbusRtuServer_GetSnapshot(
            &server_snapshot))
    {
        (void)UartConsole_Write(
            "MODBUS: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "MODBUS: app=%s server=%s service=%s state=%s "
        "direction=%s rx_depth=%u tx_length=%u "
        "profile=38400-8E1 access=READ_ONLY\r\n",
        ModbusApplication_IsInitialized() ? "READY" : "NOT_READY",
        server_snapshot.ready ? "READY" : "NOT_READY",
        service_diagnostics.ready ? "READY" : "NOT_READY",
        Rs485Service_StateToString(service_diagnostics.state),
        service_diagnostics.direction_asserted ? "TX" : "RX_SAFE",
        (unsigned int)service_diagnostics.receive_depth,
        (unsigned int)service_diagnostics.transmit_length
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "MODBUS: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "RS485_COUNTERS: rx=%lu delivered=%lu overflow=%lu "
        "rx_arm_fail=%lu invalid_tx=%lu busy_tx=%lu "
        "tx_start_fail=%lu tx_complete=%lu uart_error=%lu "
        "safe_recovery=%lu\r\n",
        (unsigned long)service_diagnostics.received_byte_count,
        (unsigned long)service_diagnostics.delivered_byte_count,
        (unsigned long)service_diagnostics.receive_overflow_count,
        (unsigned long)service_diagnostics.receive_arm_failure_count,
        (unsigned long)service_diagnostics.invalid_transmit_request_count,
        (unsigned long)service_diagnostics.busy_transmit_request_count,
        (unsigned long)service_diagnostics.transmit_start_failure_count,
        (unsigned long)service_diagnostics.successful_transmit_count,
        (unsigned long)service_diagnostics.uart_error_count,
        (unsigned long)service_diagnostics.direction_safe_recovery_count
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "MODBUS: COUNTER FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "MODBUS_COUNTERS: bytes=%lu frames=%lu addressed=%lu "
        "foreign=%lu broadcast=%lu crc=%lu length=%lu value=%lu "
        "gap=%lu overflow=%lu busy=%lu exceptions=%lu "
        "responses=%lu map_fail=%lu\r\n",
        (unsigned long)server_snapshot.received_byte_count,
        (unsigned long)server_snapshot.completed_frame_count,
        (unsigned long)server_snapshot.addressed_frame_count,
        (unsigned long)server_snapshot.foreign_frame_count,
        (unsigned long)server_snapshot.broadcast_frame_count,
        (unsigned long)server_snapshot.crc_error_count,
        (unsigned long)server_snapshot.length_error_count,
        (unsigned long)server_snapshot.invalid_value_count,
        (unsigned long)server_snapshot.gap_error_count,
        (unsigned long)server_snapshot.overflow_count,
        (unsigned long)server_snapshot.busy_drop_count,
        (unsigned long)server_snapshot.exception_response_count,
        (unsigned long)server_snapshot.response_count,
        (unsigned long)server_snapshot.register_failure_count
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "MODBUS: CORE FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Submits a state-machine event and reports the result.
 *
 * @param event State-transition event requested by the user.
 */
static void CommandHandler_RequestTransition(
    SystemEvent event
)
{
    if ((event == SYSTEM_EVENT_RUN_REQUEST) &&
        MaintenanceAuthorization_IsRunInhibited())
    {
        (void)UartConsole_Write(
            "RESULT: state transition rejected maintenance=RUN_INHIBITED\r\n"
        );
        CommandHandler_PrintState();
        return;
    }

    const bool transition_accepted =
        SystemStateMachine_HandleEvent(event);

    if (transition_accepted)
    {
        (void)UartConsole_Write(
            "RESULT: state transition accepted\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: state transition rejected\r\n"
        );
    }

    CommandHandler_PrintState();
}

/**
 * @brief Injects the diagnostic critical fault.
 */
static void CommandHandler_InjectFault(void)
{
    const bool fault_activated =
        FaultManager_Activate(
            FAULT_DIAGNOSTIC_TEST
        );

    if (fault_activated)
    {
        (void)UartConsole_Write(
            "RESULT: diagnostic fault activated\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: fault activation rejected\r\n"
        );
    }

    CommandHandler_PrintFault();
    CommandHandler_PrintState();
}

/**
 * @brief Requests clearing of the active fault.
 */
static void CommandHandler_ClearFault(void)
{
    const bool fault_cleared =
        FaultManager_Clear();

    if (fault_cleared)
    {
        (void)UartConsole_Write(
            "RESULT: fault cleared\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: fault clear rejected\r\n"
        );
    }

    CommandHandler_PrintFault();
    CommandHandler_PrintState();
}

/**
 * @brief Arms an intentional watchdog reset for hardware verification.
 */
static void CommandHandler_RequestWatchdogReset(void)
{
    const bool reset_armed =
        WatchdogManager_RequestDiagnosticReset();

    if (reset_armed)
    {
        (void)UartConsole_Write(
            "RESULT: watchdog reset armed\r\n"
        );
    }
    else
    {
        (void)UartConsole_Write(
            "RESULT: watchdog reset request rejected\r\n"
        );
    }
}

/**
 * @brief Prints all retained fault-history records from oldest to newest.
 */
static void CommandHandler_PrintFaultHistory(void)
{
    const size_t record_count =
        FaultHistory_GetCount();

    if (record_count == 0U)
    {
        (void)UartConsole_Write(
            "HISTORY: EMPTY\r\n"
        );

        return;
    }

    (void)UartConsole_Write(
        "HISTORY: OLDEST_TO_NEWEST\r\n"
    );

    for (size_t index = 0U;
         index < record_count;
         index++)
    {
        FaultHistoryRecord record;
        char output_line[160];

        if (!FaultHistory_GetRecord(
                index,
                &record))
        {
            (void)UartConsole_Write(
                "ERROR: history read failed\r\n"
            );

            continue;
        }

        const int output_length = snprintf(
            output_line,
            sizeof(output_line),
            "#%lu time=%lu ms fault=%s "
            "event=%s state=%s\r\n",
            (unsigned long)record.sequence,
            (unsigned long)record.timestamp_ms,
            FaultManager_FaultToString(
                record.fault
            ),
            FaultHistory_EventTypeToString(
                record.event_type
            ),
            SystemStateMachine_StateToString(
                record.state_after_event
            )
        );

        if ((output_length <= 0) ||
            ((size_t)output_length >=
             sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "ERROR: history formatting failed\r\n"
            );

            continue;
        }

        (void)UartConsole_Write(output_line);
    }
}

/**
 * @brief Clears all retained RAM-based fault-history records.
 */
static void CommandHandler_ClearFaultHistory(void)
{
    FaultHistory_Clear();

    (void)UartConsole_Write(
        "RESULT: fault history cleared\r\n"
    );
}

/**
 * @brief Prints cached persistent fault-journal diagnostics.
 */
static void CommandHandler_PrintPersistentFaultHistory(void)
{
    PersistentFaultHistorySnapshot snapshot;
    char output_line[360];
    int output_length;

    if (!PersistentFaultHistory_GetSnapshot(&snapshot))
    {
        (void)UartConsole_Write(
            "FAULT_JOURNAL: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "FAULT_JOURNAL: initialized=%s ready=%s conflict=%u "
        "phase=%s queue=%u records=%u next_slot=%u "
        "next_sequence=%lu boot_session=%lu\r\n",
        snapshot.initialized ? "YES" : "NO",
        snapshot.ready ? "YES" : "NO",
        snapshot.recovery_conflict ? 1U : 0U,
        PersistentFaultHistory_PhaseToString(snapshot.phase),
        (unsigned int)snapshot.queue_depth,
        (unsigned int)snapshot.valid_record_count,
        (unsigned int)snapshot.next_slot_index,
        (unsigned long)snapshot.next_sequence,
        (unsigned long)snapshot.boot_session_id
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "FAULT_JOURNAL: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "FAULT_JOURNAL_COUNTERS: scan=%lu valid=%lu empty=%lu "
        "format=%lu semantic=%lu crc=%lu recovery_io=%lu "
        "queued=%lu backfill=%lu dropped=%lu unsupported=%lu "
        "unavailable=%lu appended=%lu/%lu failed=%lu "
        "append_io=%lu verify=%lu\r\n",
        (unsigned long)snapshot.scan_chunks_read,
        (unsigned long)snapshot.scanned_valid_records,
        (unsigned long)snapshot.scanned_uncommitted_records,
        (unsigned long)snapshot.scan_format_failures,
        (unsigned long)snapshot.scan_semantic_failures,
        (unsigned long)snapshot.scan_crc_failures,
        (unsigned long)snapshot.recovery_io_failures,
        (unsigned long)snapshot.queued_records,
        (unsigned long)snapshot.backfilled_records,
        (unsigned long)snapshot.queue_drop_count,
        (unsigned long)snapshot.unsupported_record_count,
        (unsigned long)snapshot.unavailable_queue_attempts,
        (unsigned long)snapshot.successful_appends,
        (unsigned long)snapshot.append_attempts,
        (unsigned long)snapshot.failed_appends,
        (unsigned long)snapshot.append_io_failures,
        (unsigned long)snapshot.verification_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "FAULT_JOURNAL_COUNTERS: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    if (!snapshot.newest_record_valid)
    {
        (void)UartConsole_Write(
            "FAULT_JOURNAL_NEWEST: NONE\r\n"
        );
        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "FAULT_JOURNAL_NEWEST: sequence=%lu boot_session=%lu "
        "time=%lu ms fault=%s event=%s state=%s\r\n",
        (unsigned long)snapshot.newest_record.sequence,
        (unsigned long)snapshot.newest_record.boot_session_id,
        (unsigned long)snapshot.newest_record.timestamp_ms,
        FaultManager_FaultToString(snapshot.newest_record.fault),
        FaultHistory_EventTypeToString(
            snapshot.newest_record.event_type
        ),
        SystemStateMachine_StateToString(
            snapshot.newest_record.state_after_event
        )
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "FAULT_JOURNAL_NEWEST: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Prints cached persistent operating counters without media access.
 */
static void CommandHandler_PrintPersistentOperatingCounters(void)
{
    PersistentOperatingCountersSnapshot snapshot;
    char output_line[480];
    char run_time_text[21];
    int output_length;

    if (!PersistentOperatingCounters_GetSnapshot(&snapshot))
    {
        (void)UartConsole_Write(
            "OPERATING_COUNTERS: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "OPERATING_COUNTERS: initialized=%s ready=%s conflict=%u "
        "disabled=%u phase=%s pending=%u active=%u retry=%u "
        "records=%u newest_slot=%u generation=%lu next_slot=%u "
        "next_generation=%lu\r\n",
        snapshot.initialized ? "YES" : "NO",
        snapshot.ready ? "YES" : "NO",
        snapshot.recovery_conflict ? 1U : 0U,
        snapshot.writes_disabled ? 1U : 0U,
        PersistentOperatingCounters_PhaseToString(snapshot.phase),
        snapshot.checkpoint_pending ? 1U : 0U,
        snapshot.write_active ? 1U : 0U,
        snapshot.retry_waiting ? 1U : 0U,
        (unsigned int)snapshot.valid_record_count,
        (unsigned int)snapshot.newest_slot_index,
        (unsigned long)snapshot.newest_generation,
        (unsigned int)snapshot.next_slot_index,
        (unsigned long)snapshot.next_generation
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "OPERATING_COUNTERS: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    if (!CommandHandler_FormatU64(
            snapshot.total_run_time_ms,
            run_time_text,
            sizeof(run_time_text)))
    {
        (void)UartConsole_Write(
            "OPERATING_COUNTER_VALUES: FORMAT ERROR\r\n"
        );
        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "OPERATING_COUNTER_VALUES: boots=%lu last_reset=%s "
        "run_ms=%s run_entries=%lu run_exits=%lu interrupted=%lu "
        "running=%u committed_running=%u resets_unknown=%lu "
        "resets_power=%lu resets_pin=%lu resets_software=%lu "
        "resets_iwdg=%lu resets_multiple=%lu\r\n",
        (unsigned long)snapshot.boot_count,
        ResetDiagnostics_CauseToString(snapshot.last_reset_cause),
        run_time_text,
        (unsigned long)snapshot.run_entry_count,
        (unsigned long)snapshot.run_exit_count,
        (unsigned long)snapshot.interrupted_run_count,
        snapshot.running ? 1U : 0U,
        snapshot.newest_record_running ? 1U : 0U,
        (unsigned long)snapshot.reset_cause_counts[RESET_CAUSE_UNKNOWN],
        (unsigned long)snapshot.reset_cause_counts[
            RESET_CAUSE_POWER_ON_OR_BROWNOUT],
        (unsigned long)snapshot.reset_cause_counts[RESET_CAUSE_PIN],
        (unsigned long)snapshot.reset_cause_counts[RESET_CAUSE_SOFTWARE],
        (unsigned long)snapshot.reset_cause_counts[
            RESET_CAUSE_INDEPENDENT_WATCHDOG],
        (unsigned long)snapshot.reset_cause_counts[RESET_CAUSE_MULTIPLE]
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "OPERATING_COUNTER_VALUES: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "OPERATING_COUNTER_DIAGNOSTICS: scan=%lu valid=%lu "
        "empty=%lu format=%lu crc=%lu recovery_io=%lu "
        "requests=%lu coalesced=%lu writes=%lu/%lu failed=%lu "
        "write_io=%lu verify=%lu retries=%lu consecutive=%u\r\n",
        (unsigned long)snapshot.scan_reads,
        (unsigned long)snapshot.scanned_valid_records,
        (unsigned long)snapshot.scanned_uncommitted_records,
        (unsigned long)snapshot.scan_format_failures,
        (unsigned long)snapshot.scan_crc_failures,
        (unsigned long)snapshot.recovery_io_failures,
        (unsigned long)snapshot.checkpoint_requests,
        (unsigned long)snapshot.coalesced_checkpoint_requests,
        (unsigned long)snapshot.successful_writes,
        (unsigned long)snapshot.write_attempts,
        (unsigned long)snapshot.failed_writes,
        (unsigned long)snapshot.write_io_failures,
        (unsigned long)snapshot.verification_failures,
        (unsigned long)snapshot.retry_count,
        (unsigned int)snapshot.consecutive_write_failures
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "OPERATING_COUNTER_DIAGNOSTICS: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Prints the latest analog input measurement.
 */
static void CommandHandler_PrintAnalogMeasurement(void)
{
    AnalogMonitorSnapshot snapshot;
    AnalogInputBankSnapshot bank_snapshot;
    char output_line[240];

    if (!AnalogMonitor_GetSnapshot(&snapshot))
    {
        (void)UartConsole_Write(
            "ERROR: analog snapshot unavailable\r\n"
        );

        return;
    }

    const int output_length = snprintf(
        output_line,
        sizeof(output_line),
        "ANALOG: raw=%u filtered=%u "
        "voltage=%lu mV status=%s valid=%s\r\n",
        (unsigned int)snapshot.latest_raw,
        (unsigned int)snapshot.filtered_raw,
        (unsigned long)snapshot.voltage_mv,
        AnalogMonitor_RangeStatusToString(
            snapshot.range_status
        ),
        snapshot.measurement_valid ?
            "YES" :
            "NO"
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: analog formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);

    const int diagnostic_length = snprintf(
        output_line,
        sizeof(output_line),
        "ANALOG_DIAGNOSTICS: ready=%u ever_valid=%u "
        "accepted=%lu rejected=%lu stale=%lu recoveries=%lu "
        "start_failures=%lu adc_errors=%lu overruns=%lu\r\n",
        snapshot.ready ? 1U : 0U,
        snapshot.ever_valid ? 1U : 0U,
        (unsigned long)snapshot.accepted_sample_count,
        (unsigned long)snapshot.rejected_sample_count,
        (unsigned long)snapshot.stale_count,
        (unsigned long)snapshot.recovery_count,
        (unsigned long)snapshot.conversion_start_failure_count,
        (unsigned long)snapshot.adc_error_count,
        (unsigned long)snapshot.sample_overrun_count
    );

    if ((diagnostic_length <= 0) ||
        ((size_t)diagnostic_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: analog diagnostic formatting failed\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    if (!AnalogMonitor_GetBankSnapshot(&bank_snapshot))
    {
        (void)UartConsole_Write(
            "ANALOG_BANK: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    for (uint8_t channel = 0U;
         channel < bank_snapshot.channel_count;
         channel++)
    {
        const AnalogInputChannelSnapshot *channel_snapshot =
            &bank_snapshot.channels[channel];
        const int channel_length = snprintf(
            output_line,
            sizeof(output_line),
            "AI%u: raw=%u filtered=%u value=%ld unit=%s state=%s "
            "valid=%u accepted=%lu rejected=%lu stale=%lu recoveries=%lu\r\n",
            (unsigned int)channel,
            (unsigned int)channel_snapshot->latest_raw,
            (unsigned int)channel_snapshot->filtered_raw,
            (long)channel_snapshot->engineering_value,
            AnalogInputBank_UnitToString(channel_snapshot->unit),
            AnalogInputBank_StateToString(channel_snapshot->state),
            channel_snapshot->measurement_valid ? 1U : 0U,
            (unsigned long)channel_snapshot->accepted_sample_count,
            (unsigned long)channel_snapshot->rejected_sample_count,
            (unsigned long)channel_snapshot->stale_count,
            (unsigned long)channel_snapshot->recovery_count
        );

        if ((channel_length <= 0) ||
            ((size_t)channel_length >= sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "ANALOG_BANK: FORMAT ERROR\r\n"
            );
            return;
        }

        (void)UartConsole_Write(output_line);
    }
}

/**
 * @brief Prints the read-only digital input bank snapshot.
 */
static void CommandHandler_PrintDigitalInputs(void)
{
    DigitalInputBankSnapshot snapshot;
    char output_line[220];
    uint8_t valid_mask = 0U;
    uint8_t active_mask = 0U;
    uint8_t channel;
    int output_length;

    if (!DigitalInputBank_GetSnapshot(&snapshot))
    {
        (void)UartConsole_Write(
            "DIGITAL_INPUTS: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    for (channel = 0U;
         channel < snapshot.channel_count;
         channel++)
    {
        if (snapshot.channels[channel].sample_valid)
        {
            valid_mask |= (uint8_t)(1U << channel);
        }

        if (snapshot.channels[channel].debounced_active)
        {
            active_mask |= (uint8_t)(1U << channel);
        }
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "DIGITAL_INPUTS: ready=%s count=%u "
        "valid_mask=0x%02X active_mask=0x%02X\r\n",
        snapshot.initialized ? "YES" : "NO",
        (unsigned int)snapshot.channel_count,
        (unsigned int)valid_mask,
        (unsigned int)active_mask
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "DIGITAL_INPUTS: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    for (channel = 0U;
         channel < snapshot.channel_count;
         channel++)
    {
        const DigitalInputChannelSnapshot *channel_snapshot =
            &snapshot.channels[channel];

        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "DI%u: valid=%u level=%u raw=%u candidate=%u "
            "active=%u on=%lu off=%lu failures=%lu recoveries=%lu\r\n",
            (unsigned int)channel,
            channel_snapshot->sample_valid ? 1U : 0U,
            channel_snapshot->raw_level_high ? 1U : 0U,
            channel_snapshot->raw_active ? 1U : 0U,
            channel_snapshot->candidate_active ? 1U : 0U,
            channel_snapshot->debounced_active ? 1U : 0U,
            (unsigned long)channel_snapshot->activation_count,
            (unsigned long)channel_snapshot->deactivation_count,
            (unsigned long)channel_snapshot->read_failure_count,
            (unsigned long)channel_snapshot->recovery_count
        );

        if ((output_length <= 0) ||
            ((size_t)output_length >= sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "DIGITAL_INPUTS: CHANNEL FORMAT ERROR\r\n"
            );
            return;
        }

        (void)UartConsole_Write(output_line);
    }
}

/**
 * @brief Prints the read-only digital output bank snapshot.
 */
static void CommandHandler_PrintDigitalOutputs(void)
{
    DigitalOutputBankSnapshot snapshot;
    char output_line[220];
    uint8_t requested_mask = 0U;
    uint8_t applied_mask = 0U;
    uint8_t channel;
    int output_length;

    if (!DigitalOutputBank_GetSnapshot(&snapshot))
    {
        (void)UartConsole_Write(
            "DIGITAL_OUTPUTS: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    for (channel = 0U;
         channel < snapshot.channel_count;
         channel++)
    {
        if (snapshot.requested[channel])
        {
            requested_mask |= (uint8_t)(1U << channel);
        }

        if (snapshot.applied[channel])
        {
            applied_mask |= (uint8_t)(1U << channel);
        }
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "DIGITAL_OUTPUTS: ready=%s count=%u enabled=%u "
        "requested_mask=0x%02X applied_mask=0x%02X\r\n",
        snapshot.ready ? "YES" : "NO",
        (unsigned int)snapshot.channel_count,
        snapshot.driver_enabled ? 1U : 0U,
        (unsigned int)requested_mask,
        (unsigned int)applied_mask
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "DIGITAL_OUTPUTS: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "DIGITAL_OUTPUT_FAULT: supported=%s valid=%u active=%u "
        "safe_offs=%lu reason=%s\r\n",
        snapshot.fault_monitor_supported ? "YES" : "NO",
        snapshot.fault_sample_valid ? 1U : 0U,
        snapshot.driver_fault_active ? 1U : 0U,
        (unsigned long)snapshot.safe_off_count,
        DigitalOutputBank_SafeOffReasonToString(
            snapshot.last_safe_off_reason
        )
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "DIGITAL_OUTPUTS: FAULT FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    for (channel = 0U;
         channel < snapshot.channel_count;
         channel++)
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "DO%u: requested=%u applied=%u on=%lu off=%lu "
            "failures=%lu\r\n",
            (unsigned int)channel,
            snapshot.requested[channel] ? 1U : 0U,
            snapshot.applied[channel] ? 1U : 0U,
            (unsigned long)snapshot.activation_count[channel],
            (unsigned long)snapshot.deactivation_count[channel],
            (unsigned long)snapshot.write_failure_count[channel]
        );

        if ((output_length <= 0) ||
            ((size_t)output_length >= sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "DIGITAL_OUTPUTS: CHANNEL FORMAT ERROR\r\n"
            );
            return;
        }

        (void)UartConsole_Write(output_line);
    }
}

/**
 * @brief Prints one last-observed telemetry frame when available.
 */
static void CommandHandler_PrintTelemetryFrame(
    const char *label,
    const CanFrame *frame
)
{
    char output_line[180];
    int output_length;

    if ((label == NULL) ||
        (frame == NULL))
    {
        return;
    }

    if (frame->data_length !=
        CAN_SERVICE_MAX_DATA_LENGTH)
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_TELEMETRY_LAST_%s: UNAVAILABLE\r\n",
            label
        );
    }
    else
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_TELEMETRY_LAST_%s: id=0x%03lX "
            "data=%02X %02X %02X %02X %02X %02X %02X %02X\r\n",
            label,
            (unsigned long)frame->id,
            (unsigned int)frame->data[0],
            (unsigned int)frame->data[1],
            (unsigned int)frame->data[2],
            (unsigned int)frame->data[3],
            (unsigned int)frame->data[4],
            (unsigned int)frame->data[5],
            (unsigned int)frame->data[6],
            (unsigned int)frame->data[7]
        );
    }

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: FRAME FORMAT ERROR\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Prints read-only CAN telemetry and transport diagnostics.
 */
static void CommandHandler_PrintCanTelemetry(void)
{
    CanServiceDiagnostics service_diagnostics;
    CanTelemetryDiagnostics telemetry_snapshot;
    char output_line[320];
    int output_length;

    if (!CanTelemetry_GetDiagnostics(
            &telemetry_snapshot) ||
        !CanService_GetDiagnostics(
            &service_diagnostics))
    {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: SNAPSHOT UNAVAILABLE\r\n"
        );

        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "CAN_TELEMETRY: ready=%s "
        "tx_status=%lu/%lu tx_analog=%lu/%lu "
        "tx_diag=%lu/%lu events=%lu/%lu/%lu queue=%u\r\n",
        telemetry_snapshot.initialized ? "YES" : "NO",
        (unsigned long)telemetry_snapshot.status_frames_sent,
        (unsigned long)telemetry_snapshot.status_frames_skipped,
        (unsigned long)telemetry_snapshot.analog_frames_sent,
        (unsigned long)telemetry_snapshot.analog_frames_skipped,
        (unsigned long)telemetry_snapshot.diagnostic_frames_sent,
        (unsigned long)telemetry_snapshot.diagnostic_frames_skipped,
        (unsigned long)telemetry_snapshot.fault_events_enqueued,
        (unsigned long)telemetry_snapshot.fault_events_sent,
        (unsigned long)telemetry_snapshot.fault_events_dropped,
        (unsigned int)telemetry_snapshot.fault_event_queue_depth
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "CAN_TELEMETRY_RX: status=%lu analog=%lu fault=%lu "
        "diagnostic=%lu malformed=%lu retries=%lu\r\n",
        (unsigned long)telemetry_snapshot.status_frames_received,
        (unsigned long)telemetry_snapshot.analog_frames_received,
        (unsigned long)telemetry_snapshot.fault_events_received,
        (unsigned long)telemetry_snapshot.diagnostic_frames_received,
        (unsigned long)telemetry_snapshot.malformed_frames_received,
        (unsigned long)telemetry_snapshot.fault_event_retries
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: RX FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "CAN_HW: initialized=%s ready=%s mode=%s recovery=%s "
        "REC=%u TEC=%u warning=%u passive=%u bus_off=%u observed=%u\r\n",
        service_diagnostics.initialized ? "YES" : "NO",
        service_diagnostics.ready ? "YES" : "NO",
        CanService_ModeToString(
            service_diagnostics.mode
        ),
        CanService_RecoveryStateToString(
            service_diagnostics.recovery_state
        ),
        (unsigned int)service_diagnostics.receive_error_counter,
        (unsigned int)service_diagnostics.transmit_error_counter,
        service_diagnostics.error_warning_active ? 1U : 0U,
        service_diagnostics.error_passive_active ? 1U : 0U,
        service_diagnostics.bus_off_active ? 1U : 0U,
        service_diagnostics.bus_off_observed ? 1U : 0U
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: HW FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "CAN_HW_COUNTERS: tx=%lu rx=%lu busy=%lu tx_fail=%lu "
        "rx_fail=%lu bus_off=%lu recovered=%lu interrupted=%lu "
        "suppressed_tx=%lu suppressed_rx=%lu\r\n",
        (unsigned long)service_diagnostics.successful_transmissions,
        (unsigned long)service_diagnostics.successful_receptions,
        (unsigned long)service_diagnostics.transmit_mailbox_unavailable,
        (unsigned long)service_diagnostics.transmit_failures,
        (unsigned long)service_diagnostics.receive_failures,
        (unsigned long)service_diagnostics.bus_off_entries,
        (unsigned long)service_diagnostics.completed_recoveries,
        (unsigned long)service_diagnostics.recovery_interruptions,
        (unsigned long)service_diagnostics.suppressed_transmissions,
        (unsigned long)service_diagnostics.suppressed_receptions
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: HW FORMAT ERROR\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);

    CommandHandler_PrintTelemetryFrame(
        "STATUS",
        &telemetry_snapshot.last_status_frame
    );
    CommandHandler_PrintTelemetryFrame(
        "ANALOG",
        &telemetry_snapshot.last_analog_frame
    );
    CommandHandler_PrintTelemetryFrame(
        "DIAGNOSTIC",
        &telemetry_snapshot.last_diagnostic_frame
    );
    CommandHandler_PrintTelemetryFrame(
        "FAULT",
        &telemetry_snapshot.last_fault_event_frame
    );
}

/**
 * @brief Starts one non-blocking raw CAN internal-loopback diagnostic.
 */
static void CommandHandler_StartCanLoopbackTest(void)
{
    const CanLoopbackStartResult start_result =
        CanLoopbackDiagnostic_Start();

    if (start_result ==
        CAN_LOOPBACK_START_STARTED)
    {
        last_reported_can_loopback_result =
            CAN_LOOPBACK_RESULT_PENDING;

        (void)UartConsole_Write(
            "CAN_TEST: SENT\r\n"
        );

        return;
    }

    if (start_result ==
        CAN_LOOPBACK_START_SEND_FAILED)
    {
        last_reported_can_loopback_result =
            CAN_LOOPBACK_RESULT_SEND_FAILED;
    }

    (void)UartConsole_Write("CAN_TEST: ");

    (void)UartConsole_Write(
        CanLoopbackDiagnostic_StartResultToString(
            start_result
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Reports a newly completed raw CAN loopback result.
 */
static void CommandHandler_ReportCanLoopbackResult(void)
{
    CanLoopbackDiagnosticSnapshot snapshot;
    char output_line[120];

    if (!CanLoopbackDiagnostic_GetSnapshot(
            &snapshot))
    {
        return;
    }

    if (!snapshot.initialized ||
        (snapshot.result ==
         CAN_LOOPBACK_RESULT_NOT_RUN) ||
        (snapshot.result ==
         CAN_LOOPBACK_RESULT_PENDING) ||
        (snapshot.result ==
         last_reported_can_loopback_result))
    {
        return;
    }

    last_reported_can_loopback_result =
        snapshot.result;

    const int output_length = snprintf(
        output_line,
        sizeof(output_line),
        "CAN_TEST: %s duration=%lu ms\r\n",
        CanLoopbackDiagnostic_ResultToString(
            snapshot.result
        ),
        (unsigned long)snapshot.last_duration_ms
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_TEST: RESULT FORMAT ERROR\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Starts the complete safe CAN protocol integration diagnostic.
 */
static void CommandHandler_StartCanProtocolDiagnostic(void)
{
    const CanProtocolDiagnosticStartResult start_result =
        CanProtocolDiagnostic_Start();

    if (start_result ==
        CAN_PROTOCOL_DIAGNOSTIC_START_STARTED)
    {
        CanProtocolDiagnosticSnapshot snapshot;
        char output_line[80];

        last_reported_can_protocol_diagnostic_result =
            CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING;

        if (!CanProtocolDiagnostic_GetSnapshot(
                &snapshot))
        {
            (void)UartConsole_Write(
                "CAN_PROTOCOL_TEST: STARTED tests=UNAVAILABLE\r\n"
            );

            return;
        }

        const int output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_PROTOCOL_TEST: STARTED tests=%u\r\n",
            (unsigned int)snapshot.total_test_count
        );

        if ((output_length <= 0) ||
            ((size_t)output_length >=
             sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "CAN_PROTOCOL_TEST: START FORMAT ERROR\r\n"
            );

            return;
        }

        (void)UartConsole_Write(output_line);

        return;
    }

    (void)UartConsole_Write(
        "CAN_PROTOCOL_TEST: "
    );

    (void)UartConsole_Write(
        CanProtocolDiagnostic_StartResultToString(
            start_result
        )
    );

    (void)UartConsole_Write("\r\n");
}

/**
 * @brief Reports a newly completed CAN protocol diagnostic result.
 */
static void CommandHandler_ReportCanProtocolDiagnosticResult(void)
{
    CanProtocolDiagnosticSnapshot snapshot;
    char output_line[220];
    int output_length;

    if (!CanProtocolDiagnostic_GetSnapshot(
            &snapshot))
    {
        return;
    }

    if (!snapshot.initialized ||
        (snapshot.result ==
         CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN) ||
        (snapshot.result ==
         CAN_PROTOCOL_DIAGNOSTIC_RESULT_PENDING) ||
        (snapshot.result ==
         last_reported_can_protocol_diagnostic_result))
    {
        return;
    }

    last_reported_can_protocol_diagnostic_result =
        snapshot.result;

    if (snapshot.result ==
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_PASSED)
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_PROTOCOL_TEST: PASS tests=%u/%u "
            "duration=%lu ms\r\n",
            (unsigned int)snapshot.completed_test_count,
            (unsigned int)snapshot.total_test_count,
            (unsigned long)snapshot.last_duration_ms
        );
    }
    else
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "CAN_PROTOCOL_TEST: %s test=%s "
            "completed=%u/%u expected=0x%02X "
            "actual=0x%02X duration=%lu ms\r\n",
            CanProtocolDiagnostic_ResultToString(
                snapshot.result
            ),
            CanProtocolDiagnostic_TestToString(
                snapshot.failed_test
            ),
            (unsigned int)snapshot.completed_test_count,
            (unsigned int)snapshot.total_test_count,
            (unsigned int)snapshot.expected_result_code,
            (unsigned int)snapshot.actual_result_code,
            (unsigned long)snapshot.last_duration_ms
        );
    }

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "CAN_PROTOCOL_TEST: RESULT FORMAT ERROR\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);
}

/**
 * @brief Prints all PWM software state and timer hardware diagnostics.
 */
static void CommandHandler_PrintPwmStatus(void)
{
    PwmControlDiagnosticSnapshot snapshot;
    DigitalOutputBankSnapshot output_snapshot;
    char output_line[256];

    const bool counter_enabled =
        (TIM8->CR1 &
         TIM_CR1_CEN) != 0U;

    const bool main_output_enabled =
        (TIM8->BDTR &
         TIM_BDTR_MOE) != 0U;

    const uint32_t pa8_mode =
        (GPIOA->MODER >> 16U) &
        0x3U;

    const uint32_t pa8_alternate_function =
        GPIOA->AFR[1] &
        0xFU;

    if (!PwmControl_GetDiagnosticSnapshot(
            &snapshot))
    {
        (void)UartConsole_Write(
            "ERROR: PWM snapshot failed\r\n"
        );

        return;
    }

    int output_length = snprintf(
        output_line,
        sizeof(output_line),
        "PWM: ready=%s selected=%u channels=%u\r\n",
        snapshot.ready ?
            "YES" :
            "NO",
        (unsigned int)selected_pwm_channel,
        (unsigned int)snapshot.channel_count
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: PWM formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);

    for (uint8_t channel = 0U;
         channel < snapshot.channel_count;
         channel++)
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "PWM%u: requested=%u%% applied=%u%%\r\n",
            (unsigned int)channel,
            (unsigned int)snapshot.requested_percent[channel],
            (unsigned int)snapshot.applied_percent[channel]
        );

        if ((output_length <= 0) ||
            ((size_t)output_length >= sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "ERROR: PWM channel formatting failed\r\n"
            );
            return;
        }

        (void)UartConsole_Write(output_line);
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "TIM8: CNT=%lu ARR=%lu "
        "CCR=[%lu,%lu,%lu,%lu] CEN=%u "
        "CCE=[%u,%u,%u,%u] MOE=%u\r\n",
        (unsigned long)TIM8->CNT,
        (unsigned long)TIM8->ARR,
        (unsigned long)TIM8->CCR1,
        (unsigned long)TIM8->CCR2,
        (unsigned long)TIM8->CCR3,
        (unsigned long)TIM8->CCR4,
        counter_enabled ? 1U : 0U,
        ((TIM8->CCER & TIM_CCER_CC1E) != 0U) ? 1U : 0U,
        ((TIM8->CCER & TIM_CCER_CC2E) != 0U) ? 1U : 0U,
        ((TIM8->CCER & TIM_CCER_CC3E) != 0U) ? 1U : 0U,
        ((TIM8->CCER & TIM_CCER_CC4E) != 0U) ? 1U : 0U,
        main_output_enabled ? 1U : 0U
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: TIM8 formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);

#if INDUSTRIAL_CUSTOM_BOARD
    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "TIM1: CNT=%lu ARR=%lu CCR=[%lu,%lu,%lu,%lu] "
        "CEN=%u CCE=[%u,%u,%u,%u] MOE=%u\r\n",
        (unsigned long)TIM1->CNT,
        (unsigned long)TIM1->ARR,
        (unsigned long)TIM1->CCR1,
        (unsigned long)TIM1->CCR2,
        (unsigned long)TIM1->CCR3,
        (unsigned long)TIM1->CCR4,
        ((TIM1->CR1 & TIM_CR1_CEN) != 0U) ? 1U : 0U,
        ((TIM1->CCER & TIM_CCER_CC1E) != 0U) ? 1U : 0U,
        ((TIM1->CCER & TIM_CCER_CC2E) != 0U) ? 1U : 0U,
        ((TIM1->CCER & TIM_CCER_CC3E) != 0U) ? 1U : 0U,
        ((TIM1->CCER & TIM_CCER_CC4E) != 0U) ? 1U : 0U,
        ((TIM1->BDTR & TIM_BDTR_MOE) != 0U) ? 1U : 0U
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >= sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: TIM1 formatting failed\r\n"
        );
        return;
    }

    (void)UartConsole_Write(output_line);
#endif

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "PA8: mode=%lu af=%lu TIM1_clock=%u\r\n",
        (unsigned long)pa8_mode,
        (unsigned long)pa8_alternate_function,
        __HAL_RCC_TIM1_IS_CLK_ENABLED() ? 1U : 0U
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: PA8 formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);

    if (!OutputControl_GetSnapshot(&output_snapshot))
    {
        (void)UartConsole_Write(
            "DIGITAL_OUTPUTS: SNAPSHOT UNAVAILABLE\r\n"
        );
        return;
    }

    output_length = snprintf(
        output_line,
        sizeof(output_line),
        "DIGITAL_OUTPUTS: channels=%u ready=%u driver=%u "
        "fault_valid=%u fault=%u\r\n",
        (unsigned int)output_snapshot.channel_count,
        output_snapshot.ready ? 1U : 0U,
        output_snapshot.driver_enabled ? 1U : 0U,
        output_snapshot.fault_sample_valid ? 1U : 0U,
        output_snapshot.driver_fault_active ? 1U : 0U
    );

    if ((output_length <= 0) ||
        ((size_t)output_length >=
         sizeof(output_line)))
    {
        (void)UartConsole_Write(
            "ERROR: digital-output formatting failed\r\n"
        );

        return;
    }

    (void)UartConsole_Write(output_line);

    for (uint8_t channel = 0U;
         channel < output_snapshot.channel_count;
         channel++)
    {
        output_length = snprintf(
            output_line,
            sizeof(output_line),
            "DO%u: requested=%u applied=%u\r\n",
            (unsigned int)channel,
            output_snapshot.requested[channel] ? 1U : 0U,
            output_snapshot.applied[channel] ? 1U : 0U
        );

        if ((output_length <= 0) ||
            ((size_t)output_length >= sizeof(output_line)))
        {
            (void)UartConsole_Write(
                "ERROR: digital-output channel formatting failed\r\n"
            );
            return;
        }

        (void)UartConsole_Write(output_line);
    }
}

/**
 * @brief Selects the next PWM channel for manual UART commands.
 */
static void CommandHandler_SelectNextPwmChannel(void)
{
    const uint8_t channel_count =
        PwmControl_GetChannelCount();

    if (channel_count == 0U)
    {
        (void)UartConsole_Write(
            "RESULT: no PWM channels configured\r\n"
        );

        return;
    }

    selected_pwm_channel++;

    if (selected_pwm_channel >= channel_count)
    {
        selected_pwm_channel = 0U;
    }

    CommandHandler_PrintPwmStatus();
}

/**
 * @brief Sets one PWM duty-cycle target.
 *
 * @param duty_percent Requested duty cycle from 0 through 100 percent.
 */
static void CommandHandler_SetPwmDuty(
    uint8_t duty_percent
)
{
    if (!PwmControl_SetChannelDutyPercent(
            selected_pwm_channel,
            duty_percent))
    {
        (void)UartConsole_Write(
            "RESULT: PWM duty rejected\r\n"
        );

        return;
    }

    (void)UartConsole_Write(
        "RESULT: PWM duty accepted\r\n"
    );

    CommandHandler_PrintPwmStatus();
}

/**
 * @brief Clears the temporary parser state for a uNN PWM command.
 */
static void CommandHandler_ResetPwmValueEntry(void)
{
    pwm_value_entry_active = false;
    pwm_value_entry_invalid = false;
    pwm_value_digit_count = 0U;
    pwm_value_accumulator = 0U;
}

/**
 * @brief Starts receiving an arbitrary PWM duty-cycle command.
 */
static void CommandHandler_BeginPwmValueEntry(void)
{
    CommandHandler_ResetPwmValueEntry();

    pwm_value_entry_active = true;
}

/**
 * @brief Completes and validates an arbitrary PWM duty-cycle command.
 */
static void CommandHandler_FinishPwmValueEntry(void)
{
    if (pwm_value_digit_count == 0U)
    {
        (void)UartConsole_Write(
            "ERROR: PWM duty value missing\r\n"
        );

        CommandHandler_ResetPwmValueEntry();

        return;
    }

    if (pwm_value_entry_invalid ||
        (pwm_value_accumulator > 100U))
    {
        (void)UartConsole_Write(
            "ERROR: PWM duty must be 0 through 100\r\n"
        );

        CommandHandler_ResetPwmValueEntry();

        return;
    }

    CommandHandler_SetPwmDuty(
        (uint8_t)pwm_value_accumulator
    );

    CommandHandler_ResetPwmValueEntry();
}

/**
 * @brief Processes one byte belonging to a uNN PWM command.
 *
 * @param command Current UART byte.
 */
static void CommandHandler_ProcessPwmValueByte(
    uint8_t command
)
{
    if ((command == '\r') ||
        (command == '\n'))
    {
        CommandHandler_FinishPwmValueEntry();

        return;
    }

    if ((command == 0x08U) ||
        (command == 0x7FU))
    {
        if (!pwm_value_entry_invalid &&
            (pwm_value_digit_count > 0U))
        {
            pwm_value_accumulator /= 10U;
            pwm_value_digit_count--;
        }

        return;
    }

    if ((command < (uint8_t)'0') ||
        (command > (uint8_t)'9'))
    {
        pwm_value_entry_invalid = true;

        return;
    }

    if (pwm_value_digit_count >=
        PWM_COMMAND_MAX_DIGITS)
    {
        pwm_value_entry_invalid = true;

        return;
    }

    pwm_value_accumulator =
        (uint16_t)(
            (pwm_value_accumulator * 10U) +
            (uint16_t)(
                command -
                (uint8_t)'0'
            )
        );

    pwm_value_digit_count++;

    if (pwm_value_accumulator > 100U)
    {
        pwm_value_entry_invalid = true;
    }
}

void CommandHandler_Init(void)
{
    last_reported_can_loopback_result =
        CAN_LOOPBACK_RESULT_NOT_RUN;

    last_reported_can_protocol_diagnostic_result =
        CAN_PROTOCOL_DIAGNOSTIC_RESULT_NOT_RUN;

    selected_pwm_channel = 0U;

    CommandHandler_ResetPwmValueEntry();

    CommandHandler_PrintHelp();
    CommandHandler_PrintState();
    CommandHandler_PrintFault();
}

void CommandHandler_Process(void)
{
    uint8_t command = 0U;

    CommandHandler_ReportCanLoopbackResult();
    CommandHandler_ReportCanProtocolDiagnosticResult();

    if (!UartConsole_TryReadByte(
            &command))
    {
        return;
    }

    if (pwm_value_entry_active)
    {
        CommandHandler_ProcessPwmValueByte(
            command
        );

        return;
    }

    switch (command)
    {
        case 'r':
        case 'R':
            CommandHandler_RequestTransition(
                SYSTEM_EVENT_RUN_REQUEST
            );
            break;

        case 's':
        case 'S':
            CommandHandler_RequestTransition(
                SYSTEM_EVENT_STOP_REQUEST
            );
            break;

        case 'f':
        case 'F':
            CommandHandler_InjectFault();
            break;

        case 'c':
        case 'C':
            CommandHandler_ClearFault();
            break;

        case 'p':
        case 'P':
            CommandHandler_PrintState();
            break;

        case 'd':
        case 'D':
            CommandHandler_PrintFault();
            break;

        case 'h':
        case 'H':
            CommandHandler_PrintFaultHistory();
            break;

        case 'j':
        case 'J':
            CommandHandler_PrintPersistentFaultHistory();
            break;

        case 'q':
        case 'Q':
            CommandHandler_PrintPersistentOperatingCounters();
            break;

        case 'x':
        case 'X':
            CommandHandler_ClearFaultHistory();
            break;

        case 'w':
        case 'W':
            CommandHandler_RequestWatchdogReset();
            break;

        case 'k':
        case 'K':
            CommandHandler_StartCanLoopbackTest();
            break;

        case 'g':
        case 'G':
            CommandHandler_StartCanProtocolDiagnostic();
            break;

        case 'a':
        case 'A':
            CommandHandler_PrintAnalogMeasurement();
            break;

        case 't':
        case 'T':
            CommandHandler_PrintCanTelemetry();
            break;

        case 'm':
        case 'M':
            CommandHandler_PrintModbusStatus();
            break;

        case 'e':
        case 'E':
            CommandHandler_PrintStorageStatus();
            break;

        case 'i':
        case 'I':
            CommandHandler_PrintDigitalInputs();
            break;

        case 'o':
        case 'O':
            CommandHandler_PrintDigitalOutputs();
            break;

        case 'n':
        case 'N':
            CommandHandler_SelectNextPwmChannel();
            break;

        case '0':
            CommandHandler_SetPwmDuty(0U);
            break;

        case '1':
            CommandHandler_SetPwmDuty(25U);
            break;

        case '2':
            CommandHandler_SetPwmDuty(50U);
            break;

        case '3':
            CommandHandler_SetPwmDuty(75U);
            break;

        case '4':
            CommandHandler_SetPwmDuty(100U);
            break;

        case 'u':
        case 'U':
            CommandHandler_BeginPwmValueEntry();
            break;

        case 'v':
        case 'V':
            CommandHandler_PrintPwmStatus();
            break;

        case '?':
            CommandHandler_PrintHelp();
            break;

        case '\r':
        case '\n':
            break;

        default:
            (void)UartConsole_Write(
                "ERROR: unknown command\r\n"
            );
            break;
    }
}
