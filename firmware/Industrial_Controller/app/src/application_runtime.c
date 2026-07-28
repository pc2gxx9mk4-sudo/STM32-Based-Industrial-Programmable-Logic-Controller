/**
 * @file application_runtime.c
 * @brief Composes application modules above the static HAL configuration.
 */

#include "application_runtime.h"

#include "analog_input_bank.h"
#include "analog_monitor.h"
#include "application_trial_monitor.h"
#include "boot_metadata_store.h"
#include "can_addressing.h"
#include "can_control_lease.h"
#include "can_dispatcher.h"
#include "can_loopback_diagnostic.h"
#include "can_protocol.h"
#include "can_protocol_definition.h"
#include "can_protocol_diagnostic.h"
#include "can_service.h"
#include "can_telemetry.h"
#include "can_update_transport.h"
#include "command_handler.h"
#include "controller_hardware_profile.h"
#include "digital_output_bank.h"
#include "fault_history.h"
#include "fault_manager.h"
#include "firmware_trust_store.h"
#include "firmware_update_coordinator.h"
#include "firmware_version.h"
#include "fram_device.h"
#include "maintenance_authorization.h"
#include "modbus_application.h"
#include "modbus_register_map.h"
#include "nor_flash_device.h"
#include "output_control.h"
#include "persistent_configuration.h"
#include "persistent_fault_history.h"
#include "persistent_operating_counters.h"
#include "persistent_storage_scheduler.h"
#include "pwm_control.h"
#include "reset_diagnostics.h"
#include "runtime_configuration.h"
#include "safety_input.h"
#include "signed_image_verifier.h"
#include "staged_image_storage.h"
#include "status_indicator.h"
#include "storage_spi_bus.h"
#include "system_monitor.h"
#include "system_state_machine.h"
#include "uart_console.h"
#include "watchdog_manager.h"

#include "stm32f4xx_hal.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define APPLICATION_RUNTIME_LOG_BUFFER_SIZE  256U

typedef struct
{
    bool reset_cause_captured;
    bool initialized;
    bool update_stack_initialized;
    bool trial_required_modules_ready;
} ApplicationRuntimeContext;

typedef struct
{
    bool hardware_profile_ready;
    bool safety_input_ready;
    bool output_control_ready;
    bool analog_monitor_ready;
    bool runtime_configuration_ready;
    bool boot_metadata_ready;
    bool boot_metadata_loaded;
    bool maintenance_authorization_initialized;
    bool firmware_update_coordinator_initialized;
    BootMetadata startup_boot_metadata;
    RuntimeConfigurationValues runtime_values;
    CanTelemetryConfiguration telemetry_configuration;
    CanServiceConfiguration can_service_configuration;
} ApplicationRuntimeStartup;

static ApplicationRuntimeContext runtime_context;

static void ApplicationRuntime_WriteFormatted(const char *format, ...)
{
    char buffer[APPLICATION_RUNTIME_LOG_BUFFER_SIZE];
    va_list arguments;
    int length;

    if (format == NULL)
    {
        return;
    }

    va_start(arguments, format);
    length = vsnprintf(buffer, sizeof(buffer), format, arguments);
    va_end(arguments);

    if ((length > 0) && ((size_t)length < sizeof(buffer)))
    {
        (void)UartConsole_Write(buffer);
    }
}

static bool ApplicationRuntime_FirmwareUpdateIsAuthorized(void *context)
{
    (void)context;
    return MaintenanceAuthorization_IsAuthorized();
}

static bool ApplicationRuntime_ConfigureAnalogPolicy(
    RuntimeConfigurationPolicy *policy
)
{
    if ((policy == NULL) ||
        !ControllerHardwareProfile_GetAnalogInputConfiguration(
            &policy->defaults.analog_inputs))
    {
        return false;
    }

#if INDUSTRIAL_CUSTOM_BOARD
    policy->analog_limits[0] =
        (RuntimeConfigurationAnalogLimits)
        {
            .expected_unit = ANALOG_INPUT_UNIT_MILLIVOLTS,
            .expected_adc_max_raw = 4095U,
            .gain_numerator_min = 10560U,
            .gain_numerator_max = 15840U,
            .gain_denominator_min = 4095U,
            .gain_denominator_max = 4095U,
            .offset_min = -1320,
            .offset_max = 1320,
            .normal_min_min = 0,
            .normal_min_max = 1000,
            .normal_max_min = 9000,
            .normal_max_max = 12000,
            .confirmation_ms_min = 50U,
            .confirmation_ms_max = 1000U,
            .stale_timeout_ms_min = 50U,
            .stale_timeout_ms_max = 1000U
        };
    policy->analog_limits[1] =
        (RuntimeConfigurationAnalogLimits)
        {
            .expected_unit = ANALOG_INPUT_UNIT_MICROAMPS,
            .expected_adc_max_raw = 4095U,
            .gain_numerator_min = 22000U,
            .gain_numerator_max = 33000U,
            .gain_denominator_min = 4095U,
            .gain_denominator_max = 4095U,
            .offset_min = -2750,
            .offset_max = 2750,
            .normal_min_min = 0,
            .normal_min_max = 6000,
            .normal_max_min = 18000,
            .normal_max_max = 25000,
            .confirmation_ms_min = 50U,
            .confirmation_ms_max = 1000U,
            .stale_timeout_ms_min = 50U,
            .stale_timeout_ms_max = 1000U
        };
#else
    policy->analog_limits[0] =
        (RuntimeConfigurationAnalogLimits)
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
#endif

    return true;
}

static bool ApplicationRuntime_ArePwmOutputsSafe(void)
{
    PwmControlDiagnosticSnapshot snapshot;
    uint8_t channel;

    if (!PwmControl_GetDiagnosticSnapshot(&snapshot))
    {
        return false;
    }

    for (channel = 0U; channel < snapshot.channel_count; channel++)
    {
        if ((snapshot.requested_percent[channel] != 0U) ||
            (snapshot.applied_percent[channel] != 0U))
        {
            return false;
        }
    }

    return true;
}

static bool ApplicationRuntime_AreDigitalOutputsSafe(void)
{
    DigitalOutputBankSnapshot snapshot;
    uint8_t channel;

    if (!DigitalOutputBank_GetSnapshot(&snapshot) ||
        snapshot.driver_enabled)
    {
        return false;
    }

    for (channel = 0U; channel < snapshot.channel_count; channel++)
    {
        if (snapshot.requested[channel] || snapshot.applied[channel])
        {
            return false;
        }
    }

    return true;
}

static bool ApplicationRuntime_ForceMaintenanceSafeStandby(void *context)
{
    bool outputs_safe;

    (void)context;

    PwmControl_ForceSafeOff();
    (void)OutputControl_ForceSafeOff(
        OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE);

    if (SystemStateMachine_GetState() == SYSTEM_STATE_RUNNING)
    {
        (void)SystemStateMachine_HandleEvent(SYSTEM_EVENT_STOP_REQUEST);
    }

    PwmControl_ForceSafeOff();
    outputs_safe = OutputControl_ForceSafeOff(
        OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE);

    return
        outputs_safe &&
        (SystemStateMachine_GetState() != SYSTEM_STATE_RUNNING) &&
        ApplicationRuntime_ArePwmOutputsSafe() &&
        ApplicationRuntime_AreDigitalOutputsSafe();
}

static void ApplicationRuntime_ProcessMaintenanceAuthorization(void)
{
    MaintenanceAuthorizationSample sample = {0};
    CanControlLeaseSnapshot lease_snapshot;
    FirmwareUpdateCoordinatorSnapshot update_snapshot;
    bool raw_service_request = false;

    sample.raw_service_request =
        ControllerHardwareProfile_ReadServiceRequest(
            &raw_service_request) &&
        raw_service_request;
    sample.standby =
        SystemStateMachine_GetState() == SYSTEM_STATE_STANDBY;
    sample.no_active_fault = !FaultManager_IsActive();
    sample.pwm_safe = ApplicationRuntime_ArePwmOutputsSafe();
    sample.digital_outputs_safe =
        ApplicationRuntime_AreDigitalOutputsSafe();
    sample.control_lease_inactive =
        CanControlLease_GetSnapshot(&lease_snapshot) &&
        !lease_snapshot.active;
    sample.update_stack_ready =
        runtime_context.update_stack_initialized &&
        FirmwareUpdateCoordinator_IsReady() &&
        SignedImageVerifier_IsReady();
    sample.update_session_active =
        FirmwareUpdateCoordinator_GetSnapshot(&update_snapshot) &&
        update_snapshot.session_active;
    sample.watchdog_refresh_enabled =
        WatchdogManager_IsRefreshEnabled();

    MaintenanceAuthorization_Process(HAL_GetTick(), &sample);
}

static bool ApplicationRuntime_StoreConfirmedTrial(
    const BootMetadata *metadata,
    void *context
)
{
    (void)context;
    return BootMetadataStore_Store(metadata) ==
        BOOT_METADATA_STORE_RESULT_STORED;
}

static void ApplicationRuntime_ProcessApplicationTrial(void)
{
    ApplicationTrialHealthSample sample = {0};
    PwmControlDiagnosticSnapshot pwm_snapshot;
    DigitalOutputBankSnapshot output_snapshot;
    uint8_t channel;

    sample.standby =
        SystemStateMachine_GetState() == SYSTEM_STATE_STANDBY;
    sample.no_active_fault = !FaultManager_IsActive();
    sample.required_modules_ready =
        runtime_context.trial_required_modules_ready;
    sample.safety_input_inactive = !SafetyInput_IsActive();
    sample.watchdog_refresh_enabled =
        WatchdogManager_IsRefreshEnabled();

    sample.pwm_safe = PwmControl_GetDiagnosticSnapshot(&pwm_snapshot);
    if (sample.pwm_safe)
    {
        for (channel = 0U;
             channel < pwm_snapshot.channel_count;
             channel++)
        {
            if ((pwm_snapshot.requested_percent[channel] != 0U) ||
                (pwm_snapshot.applied_percent[channel] != 0U))
            {
                sample.pwm_safe = false;
            }
        }
    }

    sample.digital_outputs_safe =
        DigitalOutputBank_GetSnapshot(&output_snapshot) &&
        !output_snapshot.driver_enabled;
    if (sample.digital_outputs_safe)
    {
        for (channel = 0U;
             channel < output_snapshot.channel_count;
             channel++)
        {
            if (output_snapshot.requested[channel] ||
                output_snapshot.applied[channel])
            {
                sample.digital_outputs_safe = false;
            }
        }
    }

    ApplicationTrialMonitor_Process(HAL_GetTick(), &sample);
}

static void ApplicationRuntime_ReportHardwareProfile(
    bool hardware_profile_ready
)
{
    ApplicationRuntime_WriteFormatted(
        "HARDWARE_PROFILE: name=%s validation=%s DI=%u DO=%u ADC=%u PWM=%u\r\n",
        ControllerHardwareProfile_GetName(),
        hardware_profile_ready ? "PASS" : "FAIL",
        (unsigned int)CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT,
        (unsigned int)CONTROLLER_HARDWARE_DIGITAL_OUTPUT_COUNT,
        (unsigned int)CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT,
        (unsigned int)CONTROLLER_HARDWARE_PWM_CHANNEL_COUNT);
}

static void ApplicationRuntime_InitSafetyAndControl(
    ApplicationRuntimeStartup *startup
)
{
    MaintenanceAuthorizationConfiguration authorization_configuration =
    {
        .input_available = false,
        .debounce_ms = MAINTENANCE_AUTHORIZATION_DEFAULT_DEBOUNCE_MS,
        .qualification_ms =
            MAINTENANCE_AUTHORIZATION_DEFAULT_QUALIFICATION_MS,
        .authorization_window_ms =
            MAINTENANCE_AUTHORIZATION_DEFAULT_WINDOW_MS,
        .force_safe_standby =
            ApplicationRuntime_ForceMaintenanceSafeStandby,
        .context = NULL
    };
    startup->hardware_profile_ready =
        ControllerHardwareProfile_ValidateGeneratedConfiguration();
    authorization_configuration.input_available =
        ControllerHardwareProfile_HasServiceInput();
    ApplicationRuntime_ReportHardwareProfile(
        startup->hardware_profile_ready);

    SystemStateMachine_Init();
    FaultHistory_Init();
    FaultManager_Init();

    startup->output_control_ready = OutputControl_Init();
    if (!startup->output_control_ready)
    {
        (void)FaultManager_Activate(FAULT_OUTPUT_CONTROL);
    }

    startup->safety_input_ready = SafetyInput_Init();
    if (!startup->safety_input_ready)
    {
        (void)FaultManager_Activate(FAULT_SAFETY_INPUT);
    }

    SystemMonitor_Init();
    StatusIndicator_Init();

    if (startup->safety_input_ready)
    {
        ApplicationRuntime_WriteFormatted(
            "DIGITAL_INPUTS: READY profile=%s channels=%u\r\n",
            ControllerHardwareProfile_GetName(),
            (unsigned int)CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT);
    }
    else
    {
        (void)UartConsole_Write("DIGITAL_INPUTS: INIT FAILED\r\n");
    }

    if (startup->output_control_ready)
    {
        ApplicationRuntime_WriteFormatted(
            "DIGITAL_OUTPUTS: READY profile=%s channels=%u\r\n",
            ControllerHardwareProfile_GetName(),
            (unsigned int)OutputControl_GetChannelCount());
    }
    else
    {
        (void)UartConsole_Write("DIGITAL_OUTPUTS: INIT FAILED\r\n");
    }

    if (!PwmControl_Init())
    {
        (void)UartConsole_Write("PWM: INIT FAILED\r\n");
    }
    else
    {
        ApplicationRuntime_WriteFormatted(
            "PWM: READY channels=%u frequency=20kHz\r\n",
            (unsigned int)PwmControl_GetChannelCount());
    }

    startup->maintenance_authorization_initialized =
        MaintenanceAuthorization_Init(
        &authorization_configuration);
}

static void ApplicationRuntime_ReportRuntimeConfiguration(void)
{
    RuntimeConfigurationSnapshot snapshot;

    if (RuntimeConfiguration_GetSnapshot(&snapshot))
    {
        ApplicationRuntime_WriteFormatted(
            "RUNTIME_CONFIG: ready=%s required=%s source=%s result=%s "
            "CAN_node=%u Modbus_unit=%u telemetry=%u/%u/%ums\r\n",
            snapshot.ready ? "YES" : "NO",
            snapshot.persistent_required ? "YES" : "NO",
            RuntimeConfiguration_SourceToString(snapshot.source),
            RuntimeConfiguration_ResultToString(snapshot.last_result),
            (unsigned int)snapshot.values.can_node_id,
            (unsigned int)snapshot.values.modbus_unit_address,
            (unsigned int)snapshot.values.status_telemetry_period_ms,
            (unsigned int)snapshot.values.analog_telemetry_period_ms,
            (unsigned int)snapshot.values.diagnostic_telemetry_period_ms);
    }
}

static void ApplicationRuntime_ReportStorage(
    bool storage_spi_ready,
    bool fram_device_ready,
    bool persistent_configuration_ready,
    bool persistent_fault_history_ready,
    bool persistent_operating_counters_ready,
    bool nor_flash_ready,
    bool staged_image_storage_ready,
    bool signed_image_verifier_initialized,
    bool firmware_update_coordinator_initialized,
    bool maintenance_authorization_initialized,
    bool boot_metadata_ready
)
{
    FramDeviceSnapshot fram_snapshot;

    (void)UartConsole_Write(
        storage_spi_ready ?
        "STORAGE_SPI: READY bus=SPI2 frequency=5.25MHz mode=0 "
        "FRAM_CS=PA4 NOR_CS=PC4\r\n" :
        "STORAGE_SPI: INIT FAILED devices=DISABLED\r\n");

    (void)UartConsole_Write(
        boot_metadata_ready ?
        "BOOT_METADATA: READY automatic_actions=DISABLED diagnostic=e\r\n" :
        "BOOT_METADATA: NOT READY automatic_actions=DISABLED "
        "writes=0 diagnostic=e\r\n");

    (void)UartConsole_Write(
        staged_image_storage_ready ?
        "STAGED_IMAGE: READY slots=2 slot_size=512KiB "
        "writes=MAINTENANCE_ONLY diagnostic=e\r\n" :
        "STAGED_IMAGE: NOT READY valid_slots=0 "
        "modifying_commands=0 diagnostic=e\r\n");

    (void)UartConsole_Write(
        firmware_update_coordinator_initialized ?
        "FIRMWARE_UPDATE: LOCKED authorization=SERVICE_INPUT_REQUIRED "
        "coordinator=READY diagnostic=e\r\n" :
        "FIRMWARE_UPDATE: INIT FAILED\r\n");

    if (maintenance_authorization_initialized)
    {
        (void)UartConsole_Write(
            ControllerHardwareProfile_HasServiceInput() ?
            "MAINTENANCE: READY input=AVAILABLE authorization=LOCKED diagnostic=e\r\n" :
            "MAINTENANCE: READY input=UNAVAILABLE authorization=LOCKED diagnostic=e\r\n");
    }
    else
    {
        (void)UartConsole_Write(
            "MAINTENANCE: INIT FAILED authorization=LOCKED\r\n");
    }

    if (signed_image_verifier_initialized &&
        SignedImageVerifier_IsReady())
    {
        (void)UartConsole_Write(
            "IMAGE_VERIFY: READY algorithm=ED25519 diagnostic=e\r\n");
    }
    else if (signed_image_verifier_initialized)
    {
        (void)UartConsole_Write(
            "IMAGE_VERIFY: LOCKED trusted_keys=0 diagnostic=e\r\n");
    }
    else
    {
        (void)UartConsole_Write(
            "IMAGE_VERIFY: INIT FAILED diagnostic=e\r\n");
    }

    (void)UartConsole_Write(
        nor_flash_ready ?
        "SPI_NOR: READY device=W25Q128JV capacity=16MiB "
        "writes=COOPERATIVE_ONLY diagnostic=e\r\n" :
        "SPI_NOR: NOT READY staged_storage=DISABLED "
        "program_commands=0 erase_commands=0 diagnostic=e\r\n");

    if (fram_device_ready)
    {
        (void)UartConsole_Write("FRAM: READY device=");
        (void)UartConsole_Write(
            FramDevice_GetSnapshot(&fram_snapshot) ?
            FramDevice_ModelToString(fram_snapshot.model) :
            "UNKNOWN");
        (void)UartConsole_Write(" configuration=");
        (void)UartConsole_Write(
            persistent_configuration_ready ? "READY" : "NOT_READY");
        (void)UartConsole_Write(" fault_journal=");
        (void)UartConsole_Write(
            persistent_fault_history_ready ? "READY" : "NOT_READY");
        (void)UartConsole_Write(" operating_counters=");
        (void)UartConsole_Write(
            persistent_operating_counters_ready ?
            "READY\r\n" : "NOT_READY\r\n");
    }
    else
    {
        (void)UartConsole_Write(
            "FRAM: NOT READY configuration=DISABLED fault_journal=DISABLED "
            "operating_counters=RAM_ONLY diagnostic=e\r\n");
    }
}

static void ApplicationRuntime_InitConfigurationAndStorage(
    ApplicationRuntimeStartup *startup
)
{
    RuntimeConfigurationPolicy runtime_policy = {0};
    SignedImageVerifierConfiguration verifier_configuration = {0};
    FramDeviceBus fram_bus = {0};
    NorFlashDeviceBus nor_bus = {0};
    bool storage_spi_ready;
    bool fram_device_ready = false;
    bool persistent_configuration_ready;
    bool persistent_fault_history_ready;
    bool persistent_operating_counters_ready;
    bool nor_flash_ready = false;
    bool staged_image_storage_ready;
    bool signed_image_verifier_initialized = false;
    bool runtime_analog_policy_ready;
    const FirmwareUpdateCoordinatorConfiguration update_configuration =
    {
        .authorization_function =
            ApplicationRuntime_FirmwareUpdateIsAuthorized,
        .authorization_context = NULL,
        .inactivity_timeout_ms = FIRMWARE_UPDATE_DEFAULT_TIMEOUT_MS
    };

    storage_spi_ready = StorageSpiBus_Init();
    if (storage_spi_ready && StorageSpiBus_GetFramBus(&fram_bus))
    {
        fram_device_ready = FramDevice_Init(&fram_bus);
    }

    startup->boot_metadata_ready = BootMetadataStore_Init();
    if (startup->boot_metadata_ready)
    {
        uint32_t generation;

        startup->boot_metadata_loaded =
            BootMetadataStore_Load(
                &startup->startup_boot_metadata,
                &generation) == BOOT_METADATA_STORE_RESULT_LOADED;
    }

    persistent_configuration_ready = PersistentConfiguration_Init();

    runtime_policy.defaults.can_node_id = CAN_PROTOCOL_NODE_ID;
    runtime_policy.defaults.modbus_unit_address =
        MODBUS_REGISTER_MAP_UNIT_ADDRESS;
    runtime_policy.defaults.status_telemetry_period_ms =
        CAN_PROTOCOL_STATUS_PERIOD_MS;
    runtime_policy.defaults.analog_telemetry_period_ms =
        CAN_PROTOCOL_ANALOG_PERIOD_MS;
    runtime_policy.defaults.diagnostic_telemetry_period_ms =
        CAN_PROTOCOL_DIAGNOSTIC_PERIOD_MS;
    runtime_analog_policy_ready =
        ApplicationRuntime_ConfigureAnalogPolicy(&runtime_policy);

#if INDUSTRIAL_RELOCATED_APPLICATION
    runtime_policy.persistent_required = true;
#else
    runtime_policy.persistent_required = false;
#endif

    startup->runtime_configuration_ready =
        runtime_analog_policy_ready &&
        RuntimeConfiguration_Init(&runtime_policy);

    if (!RuntimeConfiguration_GetValues(&startup->runtime_values))
    {
        startup->runtime_values = runtime_policy.defaults;
        startup->runtime_configuration_ready = false;
    }

    if (!CanAddressing_Init(startup->runtime_values.can_node_id))
    {
        startup->runtime_configuration_ready = false;
    }

    startup->analog_monitor_ready =
        AnalogMonitor_InitWithBankConfiguration(
            &startup->runtime_values.analog_inputs);
    if (!startup->analog_monitor_ready)
    {
        (void)FaultManager_Activate(FAULT_ANALOG_MEASUREMENT_INVALID);
    }

    startup->telemetry_configuration.status_period_ms =
        startup->runtime_values.status_telemetry_period_ms;
    startup->telemetry_configuration.analog_period_ms =
        startup->runtime_values.analog_telemetry_period_ms;
    startup->telemetry_configuration.diagnostic_period_ms =
        startup->runtime_values.diagnostic_telemetry_period_ms;

    startup->can_service_configuration.normal_mode_standard_ids[0] =
        CanAddressing_GetRequestId();
    startup->can_service_configuration.normal_mode_standard_ids[1] =
        CanAddressing_GetUpdateControlRequestId();
    startup->can_service_configuration.normal_mode_standard_ids[2] =
        CanAddressing_GetUpdateDataRequestId();
    startup->can_service_configuration.recovery_holdoff_ms =
        CAN_SERVICE_DEFAULT_RECOVERY_HOLDOFF_MS;

    if (startup->analog_monitor_ready)
    {
        ApplicationRuntime_WriteFormatted(
            "ANALOG_INPUTS: READY profile=%s channels=%u\r\n",
            ControllerHardwareProfile_GetName(),
            (unsigned int)AnalogInputBank_GetChannelCount());
    }
    else
    {
        (void)UartConsole_Write("ANALOG_INPUTS: INIT FAILED\r\n");
    }
    ApplicationRuntime_ReportRuntimeConfiguration();

    persistent_fault_history_ready = PersistentFaultHistory_Init();
    persistent_operating_counters_ready =
        PersistentOperatingCounters_Init(
            ResetDiagnostics_GetCause(),
            SystemStateMachine_GetState(),
            HAL_GetTick());

    if (storage_spi_ready && StorageSpiBus_GetNorBus(&nor_bus))
    {
        nor_flash_ready = NorFlashDevice_Init(&nor_bus);
    }

    staged_image_storage_ready = StagedImageStorage_Init();
    if (FirmwareTrustStore_GetConfiguration(&verifier_configuration))
    {
        signed_image_verifier_initialized =
            SignedImageVerifier_Init(&verifier_configuration);
    }

    startup->firmware_update_coordinator_initialized =
        FirmwareUpdateCoordinator_Init(&update_configuration);

    ApplicationRuntime_ReportStorage(
        storage_spi_ready,
        fram_device_ready,
        persistent_configuration_ready,
        persistent_fault_history_ready,
        persistent_operating_counters_ready,
        nor_flash_ready,
        staged_image_storage_ready,
        signed_image_verifier_initialized,
        startup->firmware_update_coordinator_initialized,
        startup->maintenance_authorization_initialized,
        startup->boot_metadata_ready);
}

static void ApplicationRuntime_InitCommunications(
    const ApplicationRuntimeStartup *startup
)
{
    bool can_loopback_diagnostic_ready;
    bool can_protocol_diagnostic_ready;
    bool can_service_ready;
    bool can_protocol_ready = false;
    bool can_telemetry_ready = false;
    bool can_update_transport_ready = false;
    bool can_dispatcher_ready = false;
    bool modbus_application_ready;

    modbus_application_ready = ModbusApplication_InitWithUnitAddress(
        startup->runtime_values.modbus_unit_address);
    (void)UartConsole_Write(
        modbus_application_ready ?
        "MODBUS: READY profile=38400-8E1 access=READ_ONLY\r\n" :
        "MODBUS: INIT FAILED driver=DISABLED\r\n");

    can_loopback_diagnostic_ready = CanLoopbackDiagnostic_Init();
    if (!can_loopback_diagnostic_ready)
    {
        (void)UartConsole_Write("CAN_DIAGNOSTIC: INIT FAILED\r\n");
    }

    can_protocol_diagnostic_ready = CanProtocolDiagnostic_Init();
    if (!can_protocol_diagnostic_ready)
    {
        (void)UartConsole_Write(
            "CAN_PROTOCOL_DIAGNOSTIC: INIT FAILED\r\n");
    }

    can_service_ready = CanService_Init(
        &startup->can_service_configuration);
    if (!can_service_ready)
    {
        (void)UartConsole_Write("CAN: INIT FAILED\r\n");
        return;
    }

    ApplicationRuntime_WriteFormatted(
        "CAN: READY mode=%s bitrate=500k\r\n",
        CanService_ModeToString(CanService_GetMode()));

    can_protocol_ready = CanProtocol_Init();
    (void)UartConsole_Write(
        can_protocol_ready ?
        "CAN_PROTOCOL: READY\r\n" :
        "CAN_PROTOCOL: INIT FAILED\r\n");

    if (can_protocol_ready)
    {
        can_telemetry_ready = CanTelemetry_InitWithConfiguration(
            &startup->telemetry_configuration);
        (void)UartConsole_Write(
            can_telemetry_ready ?
            "CAN_TELEMETRY: READY configured_periods=YES\r\n" :
            "CAN_TELEMETRY: INIT FAILED\r\n");
    }

    can_update_transport_ready = CanUpdateTransport_Init();
    (void)UartConsole_Write(
        can_update_transport_ready ?
        "CAN_UPDATE: READY protocol=1.0 mode=STOP_AND_WAIT "
        "authorization=LOCKED diagnostic=e\r\n" :
        "CAN_UPDATE: INIT FAILED\r\n");

    if (can_protocol_ready &&
        can_telemetry_ready &&
        can_update_transport_ready &&
        can_loopback_diagnostic_ready &&
        can_protocol_diagnostic_ready)
    {
        can_dispatcher_ready = CanDispatcher_Init();
    }

    (void)UartConsole_Write(
        can_dispatcher_ready ?
        "CAN_DISPATCHER: READY\r\n" :
        "CAN_DISPATCHER: INIT FAILED\r\n");
}

static void ApplicationRuntime_CompleteStartup(
    const ApplicationRuntimeStartup *startup
)
{
    const ApplicationTrialMonitorConfiguration trial_configuration =
    {
        .product_id = FIRMWARE_PRODUCT_ID,
        .release_counter = FIRMWARE_RELEASE_COUNTER,
        .store = ApplicationRuntime_StoreConfirmedTrial,
        .context = NULL
    };
    bool trial_monitor_initialized;

    if (startup->runtime_configuration_ready &&
        startup->hardware_profile_ready &&
        startup->safety_input_ready &&
        startup->output_control_ready &&
        PwmControl_IsReady() &&
        startup->analog_monitor_ready)
    {
        (void)SystemStateMachine_HandleEvent(
            SYSTEM_EVENT_INITIALIZATION_COMPLETE);
    }
    else
    {
        (void)UartConsole_Write(
            "STARTUP: HELD state=INITIALIZING reason=REQUIRED_MODULE\r\n");
    }

    ApplicationRuntime_WriteFormatted(
        "RESET_CAUSE: %s\r\n",
        ResetDiagnostics_CauseToString(ResetDiagnostics_GetCause()));

    CommandHandler_Init();
    WatchdogManager_Init();

    runtime_context.trial_required_modules_ready =
        startup->hardware_profile_ready &&
        startup->safety_input_ready &&
        startup->output_control_ready &&
        PwmControl_IsReady() &&
        startup->analog_monitor_ready &&
        startup->boot_metadata_ready &&
        startup->runtime_configuration_ready;

    trial_monitor_initialized = ApplicationTrialMonitor_Init(
        &trial_configuration,
#if INDUSTRIAL_RELOCATED_APPLICATION
        startup->boot_metadata_loaded ?
            &startup->startup_boot_metadata : NULL
#else
        NULL
#endif
    );

#if !INDUSTRIAL_RELOCATED_APPLICATION
    (void)startup->boot_metadata_loaded;
#endif

    if (!trial_monitor_initialized)
    {
        (void)UartConsole_Write(
            "APPLICATION_TRIAL: INIT FAILED diagnostic=e\r\n");
    }
}

void ApplicationRuntime_CaptureResetCause(void)
{
    if (!runtime_context.reset_cause_captured)
    {
        ResetDiagnostics_CaptureAndClear();
        runtime_context.reset_cause_captured = true;
    }
}

bool ApplicationRuntime_Init(void)
{
    ApplicationRuntimeStartup startup;

    if (runtime_context.initialized)
    {
        return true;
    }

    if (!runtime_context.reset_cause_captured)
    {
        return false;
    }

    (void)memset(&startup, 0, sizeof(startup));
    ApplicationRuntime_InitSafetyAndControl(&startup);
    ApplicationRuntime_InitConfigurationAndStorage(&startup);
    ApplicationRuntime_InitCommunications(&startup);
    ApplicationRuntime_CompleteStartup(&startup);

    runtime_context.update_stack_initialized =
        startup.firmware_update_coordinator_initialized;
    runtime_context.initialized = true;
    return true;
}

void ApplicationRuntime_Process(void)
{
    uint32_t persistence_tick_ms;

    if (!runtime_context.initialized)
    {
        return;
    }

    SystemMonitor_Process();
    SafetyInput_Process();
    AnalogMonitor_Process();
    ApplicationRuntime_ProcessMaintenanceAuthorization();

    ModbusApplication_Process();

    CanService_Process();
    CanDispatcher_Process();
    CanLoopbackDiagnostic_Process();
    CanProtocolDiagnostic_Process();
    CanProtocol_Process();
    CanUpdateTransport_Process();
    CanTelemetry_Process();

    CommandHandler_Process();

    OutputControl_Process();
    PwmControl_Process();

    persistence_tick_ms = HAL_GetTick();
    SignedImageVerifier_Process();
    FirmwareUpdateCoordinator_Process(persistence_tick_ms);
    PersistentStorageScheduler_Process(
        SystemStateMachine_GetState(),
        persistence_tick_ms);

    StatusIndicator_Process();
    WatchdogManager_Process();
    ApplicationRuntime_ProcessApplicationTrial();
}
