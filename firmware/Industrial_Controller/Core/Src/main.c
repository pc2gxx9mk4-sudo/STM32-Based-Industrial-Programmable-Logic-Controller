/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "adc.h"
#include "can.h"
#if INDUSTRIAL_CUSTOM_BOARD
#include "dma.h"
#endif
#include "iwdg.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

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
#include "status_indicator.h"
#include "staged_image_storage.h"
#include "storage_spi_bus.h"
#include "system_monitor.h"
#include "system_state_machine.h"
#include "uart_console.h"
#include "watchdog_manager.h"

#include <stddef.h>
#include <stdio.h>

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/**
 * @brief Reports current physical maintenance authority to the coordinator.
 *
 * The current NUCLEO profile initializes the authority manager with no input,
 * so this remains false until a reviewed custom-PCB adapter is generated.
 */
static bool Main_FirmwareUpdateIsAuthorized(void *context)
{
  (void)context;
  return MaintenanceAuthorization_IsAuthorized();
}

static bool Main_ConfigureRuntimeAnalogPolicy(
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

static bool Main_ArePwmOutputsSafe(void)
{
  PwmControlDiagnosticSnapshot snapshot;

  if (!PwmControl_GetDiagnosticSnapshot(&snapshot))
  {
    return false;
  }

  for (uint8_t channel = 0U;
       channel < snapshot.channel_count;
       channel++)
  {
    if ((snapshot.requested_percent[channel] != 0U) ||
        (snapshot.applied_percent[channel] != 0U))
    {
      return false;
    }
  }

  return true;
}

static bool Main_AreDigitalOutputsSafe(void)
{
  DigitalOutputBankSnapshot snapshot;

  if (!DigitalOutputBank_GetSnapshot(&snapshot) ||
      snapshot.driver_enabled)
  {
    return false;
  }

  for (uint8_t channel = 0U;
       channel < snapshot.channel_count;
       channel++)
  {
    if (snapshot.requested[channel] || snapshot.applied[channel])
    {
      return false;
    }
  }

  return true;
}

static bool Main_ForceMaintenanceSafeStandby(void *context)
{
  (void)context;

  PwmControl_ForceSafeOff();
  (void)OutputControl_ForceSafeOff(
      OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE
  );

  if (SystemStateMachine_GetState() == SYSTEM_STATE_RUNNING)
  {
    (void)SystemStateMachine_HandleEvent(
        SYSTEM_EVENT_STOP_REQUEST
    );
  }

  PwmControl_ForceSafeOff();
  const bool outputs_safe = OutputControl_ForceSafeOff(
      OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE
  );

  return
      outputs_safe &&
      (SystemStateMachine_GetState() != SYSTEM_STATE_RUNNING) &&
      Main_ArePwmOutputsSafe() &&
      Main_AreDigitalOutputsSafe();
}

static void Main_ProcessMaintenanceAuthorization(
    bool update_stack_ready
)
{
  MaintenanceAuthorizationSample sample = {0};
  bool raw_service_request = false;
  CanControlLeaseSnapshot lease_snapshot;
  FirmwareUpdateCoordinatorSnapshot update_snapshot;

  sample.raw_service_request =
      ControllerHardwareProfile_ReadServiceRequest(
          &raw_service_request) &&
      raw_service_request;
  sample.standby =
      SystemStateMachine_GetState() == SYSTEM_STATE_STANDBY;
  sample.no_active_fault = !FaultManager_IsActive();
  sample.pwm_safe = Main_ArePwmOutputsSafe();
  sample.digital_outputs_safe = Main_AreDigitalOutputsSafe();
  sample.control_lease_inactive =
      CanControlLease_GetSnapshot(&lease_snapshot) &&
      !lease_snapshot.active;
  sample.update_stack_ready = update_stack_ready;
  sample.update_session_active =
      FirmwareUpdateCoordinator_GetSnapshot(&update_snapshot) &&
      update_snapshot.session_active;
  sample.watchdog_refresh_enabled =
      WatchdogManager_IsRefreshEnabled();

  MaintenanceAuthorization_Process(HAL_GetTick(), &sample);
}

static bool Main_StoreConfirmedTrial(
    const BootMetadata *metadata,
    void *context
)
{
  (void)context;
  return BootMetadataStore_Store(metadata) ==
      BOOT_METADATA_STORE_RESULT_STORED;
}

static void Main_ProcessApplicationTrial(bool required_modules_ready)
{
  ApplicationTrialHealthSample sample = {0};
  PwmControlDiagnosticSnapshot pwm_snapshot;
  DigitalOutputBankSnapshot output_snapshot;

  sample.standby =
      SystemStateMachine_GetState() == SYSTEM_STATE_STANDBY;
  sample.no_active_fault = !FaultManager_IsActive();
  sample.required_modules_ready = required_modules_ready;
  sample.safety_input_inactive = !SafetyInput_IsActive();
  sample.watchdog_refresh_enabled =
      WatchdogManager_IsRefreshEnabled();

  sample.pwm_safe = PwmControl_GetDiagnosticSnapshot(&pwm_snapshot);
  if (sample.pwm_safe)
  {
    for (uint8_t channel = 0U;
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
    for (uint8_t channel = 0U;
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

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  bool can_loopback_diagnostic_ready;
  bool can_protocol_diagnostic_ready;
  bool can_service_ready;
  bool can_protocol_ready = false;
  bool can_telemetry_ready = false;
  bool can_update_transport_ready = false;
  bool can_dispatcher_ready = false;
  bool safety_input_ready;
  bool output_control_ready;
  bool analog_monitor_ready;
  bool modbus_application_ready;
  bool storage_spi_ready;
  bool fram_device_ready = false;
  bool boot_metadata_ready = false;
  bool boot_metadata_loaded = false;
  bool nor_flash_ready = false;
  bool staged_image_storage_ready = false;
  bool firmware_update_coordinator_initialized = false;
  bool signed_image_verifier_initialized = false;
  bool maintenance_authorization_initialized = false;
  bool trial_monitor_initialized = false;
  bool trial_required_modules_ready = false;
  bool hardware_profile_ready = false;
  bool runtime_analog_policy_ready = false;
  BootMetadata startup_boot_metadata;
  bool persistent_configuration_ready;
  bool runtime_configuration_ready = false;
  bool persistent_fault_history_ready;
  bool persistent_operating_counters_ready;
  FramDeviceBus fram_bus = {0};
  NorFlashDeviceBus nor_bus = {0};
  SignedImageVerifierConfiguration signed_image_configuration = {0};
  RuntimeConfigurationPolicy runtime_configuration_policy = {0};
  RuntimeConfigurationValues runtime_configuration_values = {0};
  CanTelemetryConfiguration telemetry_configuration = {0};
  const FirmwareUpdateCoordinatorConfiguration
      firmware_update_configuration =
  {
    .authorization_function = Main_FirmwareUpdateIsAuthorized,
    .authorization_context = NULL,
    .inactivity_timeout_ms = FIRMWARE_UPDATE_DEFAULT_TIMEOUT_MS
  };
  MaintenanceAuthorizationConfiguration
      maintenance_authorization_configuration =
  {
    .input_available = false,
    .debounce_ms = MAINTENANCE_AUTHORIZATION_DEFAULT_DEBOUNCE_MS,
    .qualification_ms =
        MAINTENANCE_AUTHORIZATION_DEFAULT_QUALIFICATION_MS,
    .authorization_window_ms =
        MAINTENANCE_AUTHORIZATION_DEFAULT_WINDOW_MS,
    .force_safe_standby = Main_ForceMaintenanceSafeStandby,
    .context = NULL
  };
  CanServiceConfiguration can_service_configuration = {0};

  /*
   * Capture the reset source before application initialization changes
   * the reset diagnostic flags.
   */
  ResetDiagnostics_CaptureAndClear();

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
#if INDUSTRIAL_CUSTOM_BOARD
  MX_DMA_Init();
#endif
  MX_USART2_UART_Init();
  MX_CAN1_Init();
  MX_ADC1_Init();
  MX_TIM8_Init();
#if INDUSTRIAL_CUSTOM_BOARD
  MX_TIM1_Init();
#endif
  MX_USART3_UART_Init();
  MX_TIM2_Init();
  MX_SPI2_Init();

  hardware_profile_ready =
      ControllerHardwareProfile_ValidateGeneratedConfiguration();
  maintenance_authorization_configuration.input_available =
      ControllerHardwareProfile_HasServiceInput();

  {
    char profile_line[160];
    const int profile_length = snprintf(
        profile_line,
        sizeof(profile_line),
        "HARDWARE_PROFILE: name=%s validation=%s DI=%u DO=%u ADC=%u PWM=%u\r\n",
        ControllerHardwareProfile_GetName(),
        hardware_profile_ready ? "PASS" : "FAIL",
        (unsigned int)CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT,
        (unsigned int)CONTROLLER_HARDWARE_DIGITAL_OUTPUT_COUNT,
        (unsigned int)CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT,
        (unsigned int)CONTROLLER_HARDWARE_PWM_CHANNEL_COUNT
    );

    if ((profile_length > 0) &&
        ((size_t)profile_length < sizeof(profile_line)))
    {
      (void)UartConsole_Write(profile_line);
    }
  }

  /*
   * MX_IWDG_Init() is intentionally not called here.
   * WatchdogManager_Init() starts the watchdog after startup completes.
   */
  /* USER CODE BEGIN 2 */

  /*
   * Initialize application state and fault-management modules before
   * enabling controlled outputs or communication command processing.
   */
  SystemStateMachine_Init();
  FaultHistory_Init();
  FaultManager_Init();

  /*
   * Initialize the digital output in its safe disabled state.
   */
  output_control_ready = OutputControl_Init();

  if (!output_control_ready)
  {
    (void)FaultManager_Activate(
        FAULT_OUTPUT_CONTROL
    );
  }

  /*
   * Initialize input-monitoring and diagnostic modules.
   */
  safety_input_ready = SafetyInput_Init();

  if (!safety_input_ready)
  {
    (void)FaultManager_Activate(
        FAULT_SAFETY_INPUT
    );
  }
  SystemMonitor_Init();
  StatusIndicator_Init();

  if (safety_input_ready)
  {
    char input_line[120];
    const int input_length = snprintf(
        input_line,
        sizeof(input_line),
        "DIGITAL_INPUTS: READY profile=%s channels=%u\r\n",
        ControllerHardwareProfile_GetName(),
        (unsigned int)CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT
    );
    if ((input_length > 0) &&
        ((size_t)input_length < sizeof(input_line)))
    {
      (void)UartConsole_Write(input_line);
    }
  }
  else
  {
    (void)UartConsole_Write(
        "DIGITAL_INPUTS: INIT FAILED\r\n"
    );
  }

  if (output_control_ready)
  {
    char output_line[120];
    const int output_length = snprintf(
        output_line,
        sizeof(output_line),
        "DIGITAL_OUTPUTS: READY profile=%s channels=%u\r\n",
        ControllerHardwareProfile_GetName(),
        (unsigned int)OutputControl_GetChannelCount()
    );
    if ((output_length > 0) &&
        ((size_t)output_length < sizeof(output_line)))
    {
      (void)UartConsole_Write(output_line);
    }
  }
  else
  {
    (void)UartConsole_Write(
        "DIGITAL_OUTPUTS: INIT FAILED\r\n"
    );
  }

  /*
   * TIM8 was configured by MX_TIM8_Init(). Start PWM only after the state
   * machine and fault manager are ready.
   */
  if (!PwmControl_Init())
  {
    (void)UartConsole_Write(
        "PWM: INIT FAILED\r\n"
    );
  }
  else
  {
    char pwm_line[80];
    const int pwm_length = snprintf(
        pwm_line,
        sizeof(pwm_line),
        "PWM: READY channels=%u frequency=20kHz\r\n",
        (unsigned int)PwmControl_GetChannelCount()
    );
    if ((pwm_length > 0) &&
        ((size_t)pwm_length < sizeof(pwm_line)))
    {
      (void)UartConsole_Write(pwm_line);
    }
  }

  maintenance_authorization_initialized =
      MaintenanceAuthorization_Init(
          &maintenance_authorization_configuration
      );

  /*
   * Initialize exclusive SPI2 ownership before probing optional external
   * storage. Initialization is read-only: no media write is performed.
   */
  storage_spi_ready = StorageSpiBus_Init();

  if (storage_spi_ready &&
      StorageSpiBus_GetFramBus(&fram_bus))
  {
    fram_device_ready = FramDevice_Init(&fram_bus);
  }

  boot_metadata_ready = BootMetadataStore_Init();

  if (boot_metadata_ready)
  {
    uint32_t boot_metadata_generation;
    boot_metadata_loaded =
        BootMetadataStore_Load(
            &startup_boot_metadata,
            &boot_metadata_generation) ==
        BOOT_METADATA_STORE_RESULT_LOADED;
  }

  persistent_configuration_ready =
      PersistentConfiguration_Init();

  runtime_configuration_policy.defaults.can_node_id =
      CAN_PROTOCOL_NODE_ID;
  runtime_configuration_policy.defaults.modbus_unit_address =
      MODBUS_REGISTER_MAP_UNIT_ADDRESS;
  runtime_configuration_policy.defaults.status_telemetry_period_ms =
      CAN_PROTOCOL_STATUS_PERIOD_MS;
  runtime_configuration_policy.defaults.analog_telemetry_period_ms =
      CAN_PROTOCOL_ANALOG_PERIOD_MS;
  runtime_configuration_policy.defaults.diagnostic_telemetry_period_ms =
      CAN_PROTOCOL_DIAGNOSTIC_PERIOD_MS;
  runtime_analog_policy_ready =
      Main_ConfigureRuntimeAnalogPolicy(
          &runtime_configuration_policy
      );

#if INDUSTRIAL_RELOCATED_APPLICATION
  runtime_configuration_policy.persistent_required = true;
#else
  runtime_configuration_policy.persistent_required = false;
#endif

  runtime_configuration_ready =
      runtime_analog_policy_ready &&
      RuntimeConfiguration_Init(
          &runtime_configuration_policy
      );

  if (!RuntimeConfiguration_GetValues(&runtime_configuration_values))
  {
    runtime_configuration_values = runtime_configuration_policy.defaults;
    runtime_configuration_ready = false;
  }

  if (!CanAddressing_Init(runtime_configuration_values.can_node_id))
  {
    runtime_configuration_ready = false;
  }

  analog_monitor_ready = AnalogMonitor_InitWithBankConfiguration(
      &runtime_configuration_values.analog_inputs
  );

  if (!analog_monitor_ready)
  {
    (void)FaultManager_Activate(
        FAULT_ANALOG_MEASUREMENT_INVALID
    );
  }

  telemetry_configuration.status_period_ms =
      runtime_configuration_values.status_telemetry_period_ms;
  telemetry_configuration.analog_period_ms =
      runtime_configuration_values.analog_telemetry_period_ms;
  telemetry_configuration.diagnostic_period_ms =
      runtime_configuration_values.diagnostic_telemetry_period_ms;

  can_service_configuration.normal_mode_standard_ids[0] =
      CanAddressing_GetRequestId();
  can_service_configuration.normal_mode_standard_ids[1] =
      CanAddressing_GetUpdateControlRequestId();
  can_service_configuration.normal_mode_standard_ids[2] =
      CanAddressing_GetUpdateDataRequestId();
  can_service_configuration.recovery_holdoff_ms =
      CAN_SERVICE_DEFAULT_RECOVERY_HOLDOFF_MS;

  if (analog_monitor_ready)
  {
    char analog_line[120];
    const int analog_length = snprintf(
        analog_line,
        sizeof(analog_line),
        "ANALOG_INPUTS: READY profile=%s channels=%u\r\n",
        ControllerHardwareProfile_GetName(),
        (unsigned int)AnalogInputBank_GetChannelCount()
    );
    if ((analog_length > 0) &&
        ((size_t)analog_length < sizeof(analog_line)))
    {
      (void)UartConsole_Write(analog_line);
    }
  }
  else
  {
    (void)UartConsole_Write(
        "ANALOG_INPUTS: INIT FAILED\r\n"
    );
  }

  {
    RuntimeConfigurationSnapshot runtime_snapshot;
    char runtime_line[240];

    if (RuntimeConfiguration_GetSnapshot(&runtime_snapshot))
    {
      const int runtime_length = snprintf(
          runtime_line,
          sizeof(runtime_line),
          "RUNTIME_CONFIG: ready=%s required=%s source=%s result=%s "
          "CAN_node=%u Modbus_unit=%u telemetry=%u/%u/%ums\r\n",
          runtime_snapshot.ready ? "YES" : "NO",
          runtime_snapshot.persistent_required ? "YES" : "NO",
          RuntimeConfiguration_SourceToString(runtime_snapshot.source),
          RuntimeConfiguration_ResultToString(runtime_snapshot.last_result),
          (unsigned int)runtime_snapshot.values.can_node_id,
          (unsigned int)runtime_snapshot.values.modbus_unit_address,
          (unsigned int)runtime_snapshot.values.status_telemetry_period_ms,
          (unsigned int)runtime_snapshot.values.analog_telemetry_period_ms,
          (unsigned int)runtime_snapshot.values.diagnostic_telemetry_period_ms
      );

      if ((runtime_length > 0) &&
          ((size_t)runtime_length < sizeof(runtime_line)))
      {
        (void)UartConsole_Write(runtime_line);
      }
    }
  }

  persistent_fault_history_ready =
      PersistentFaultHistory_Init();

  persistent_operating_counters_ready =
      PersistentOperatingCounters_Init(
          ResetDiagnostics_GetCause(),
          SystemStateMachine_GetState(),
          HAL_GetTick()
      );

  if (storage_spi_ready &&
      StorageSpiBus_GetNorBus(&nor_bus))
  {
    nor_flash_ready = NorFlashDevice_Init(&nor_bus);
  }

  staged_image_storage_ready =
      StagedImageStorage_Init();

  if (FirmwareTrustStore_GetConfiguration(
          &signed_image_configuration))
  {
    signed_image_verifier_initialized =
        SignedImageVerifier_Init(&signed_image_configuration);
  }

  firmware_update_coordinator_initialized =
      FirmwareUpdateCoordinator_Init(
          &firmware_update_configuration
      );

  if (storage_spi_ready)
  {
    (void)UartConsole_Write(
        "STORAGE_SPI: READY bus=SPI2 frequency=5.25MHz mode=0 "
        "FRAM_CS=PA4 NOR_CS=PC4\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "STORAGE_SPI: INIT FAILED devices=DISABLED\r\n"
    );
  }

  if (boot_metadata_ready)
  {
    (void)UartConsole_Write(
        "BOOT_METADATA: READY automatic_actions=DISABLED diagnostic=e\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "BOOT_METADATA: NOT READY automatic_actions=DISABLED "
        "writes=0 diagnostic=e\r\n"
    );
  }

  if (staged_image_storage_ready)
  {
    (void)UartConsole_Write(
        "STAGED_IMAGE: READY slots=2 slot_size=512KiB "
        "writes=MAINTENANCE_ONLY diagnostic=e\r\n"
    );
  }

  else
  {
    (void)UartConsole_Write(
        "STAGED_IMAGE: NOT READY valid_slots=0 "
        "modifying_commands=0 diagnostic=e\r\n"
    );
  }

  if (firmware_update_coordinator_initialized)
  {
    (void)UartConsole_Write(
        "FIRMWARE_UPDATE: LOCKED authorization=SERVICE_INPUT_REQUIRED "
        "coordinator=READY diagnostic=e\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "FIRMWARE_UPDATE: INIT FAILED\r\n"
    );
  }

  if (maintenance_authorization_initialized)
  {
    (void)UartConsole_Write(
        ControllerHardwareProfile_HasServiceInput() ?
        "MAINTENANCE: READY input=AVAILABLE authorization=LOCKED diagnostic=e\r\n" :
        "MAINTENANCE: READY input=UNAVAILABLE authorization=LOCKED diagnostic=e\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "MAINTENANCE: INIT FAILED authorization=LOCKED\r\n"
    );
  }

  if (signed_image_verifier_initialized &&
      SignedImageVerifier_IsReady())
  {
    (void)UartConsole_Write(
        "IMAGE_VERIFY: READY algorithm=ED25519 diagnostic=e\r\n"
    );
  }
  else if (signed_image_verifier_initialized)
  {
    (void)UartConsole_Write(
        "IMAGE_VERIFY: LOCKED trusted_keys=0 diagnostic=e\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "IMAGE_VERIFY: INIT FAILED diagnostic=e\r\n"
    );
  }

  if (nor_flash_ready)
  {
    (void)UartConsole_Write(
        "SPI_NOR: READY device=W25Q128JV capacity=16MiB "
        "writes=COOPERATIVE_ONLY diagnostic=e\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "SPI_NOR: NOT READY staged_storage=DISABLED "
        "program_commands=0 erase_commands=0 diagnostic=e\r\n"
    );
  }

  if (fram_device_ready)
  {
    FramDeviceSnapshot fram_snapshot;

    (void)UartConsole_Write(
        "FRAM: READY device="
    );

    (void)UartConsole_Write(
        FramDevice_GetSnapshot(&fram_snapshot) ?
        FramDevice_ModelToString(fram_snapshot.model) :
        "UNKNOWN"
    );

    (void)UartConsole_Write(" configuration=");

    (void)UartConsole_Write(
        persistent_configuration_ready ? "READY" : "NOT_READY"
    );

    (void)UartConsole_Write(
        " fault_journal="
    );

    (void)UartConsole_Write(
        persistent_fault_history_ready ? "READY" : "NOT_READY"
    );

    (void)UartConsole_Write(
        " operating_counters="
    );

    (void)UartConsole_Write(
        persistent_operating_counters_ready ?
            "READY\r\n" :
            "NOT_READY\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "FRAM: NOT READY configuration=DISABLED fault_journal=DISABLED "
        "operating_counters=RAM_ONLY "
        "diagnostic=e\r\n"
    );
  }

  /*
   * Start the read-only Modbus server only after every register-map owner has
   * completed initialization. The RS-485 driver remains disabled on failure.
   */
  modbus_application_ready =
      ModbusApplication_InitWithUnitAddress(
          runtime_configuration_values.modbus_unit_address
      );

  if (modbus_application_ready)
  {
    (void)UartConsole_Write(
        "MODBUS: READY profile=38400-8E1 access=READ_ONLY\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "MODBUS: INIT FAILED driver=DISABLED\r\n"
    );
  }

  /*
   * Initialize diagnostic modules before CAN transport startup. They do not
   * transmit until explicitly started through the UART diagnostic console.
   */
  can_loopback_diagnostic_ready =
      CanLoopbackDiagnostic_Init();

  if (!can_loopback_diagnostic_ready)
  {
    (void)UartConsole_Write(
        "CAN_DIAGNOSTIC: INIT FAILED\r\n"
    );
  }

  can_protocol_diagnostic_ready =
      CanProtocolDiagnostic_Init();

  if (!can_protocol_diagnostic_ready)
  {
    (void)UartConsole_Write(
        "CAN_PROTOCOL_DIAGNOSTIC: INIT FAILED\r\n"
    );
  }

  /*
   * Start the CAN transport service after CubeMX peripheral initialization.
   * CanService validates the generated mode and mode-specific safety policy.
   */
  can_service_ready =
      CanService_Init(
          &can_service_configuration
      );

  if (can_service_ready)
  {
    (void)UartConsole_Write(
        "CAN: READY mode="
    );

    (void)UartConsole_Write(
        CanService_ModeToString(
            CanService_GetMode()
        )
    );

    (void)UartConsole_Write(
        " bitrate=500k\r\n"
    );

    can_protocol_ready =
        CanProtocol_Init();

    if (can_protocol_ready)
    {
      (void)UartConsole_Write(
          "CAN_PROTOCOL: READY\r\n"
      );
    }
    else
    {
      (void)UartConsole_Write(
          "CAN_PROTOCOL: INIT FAILED\r\n"
      );
    }

    if (can_protocol_ready)
    {
      can_telemetry_ready =
          CanTelemetry_InitWithConfiguration(
              &telemetry_configuration
          );

      if (can_telemetry_ready)
      {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: READY configured_periods=YES\r\n"
        );
      }
      else
      {
        (void)UartConsole_Write(
            "CAN_TELEMETRY: INIT FAILED\r\n"
        );
      }
    }

    can_update_transport_ready =
        CanUpdateTransport_Init();

    if (can_update_transport_ready)
    {
      (void)UartConsole_Write(
          "CAN_UPDATE: READY protocol=1.0 mode=STOP_AND_WAIT "
          "authorization=LOCKED diagnostic=e\r\n"
      );
    }
    else
    {
      (void)UartConsole_Write(
          "CAN_UPDATE: INIT FAILED\r\n"
      );
    }

    /*
     * The dispatcher becomes the sole CAN receive owner only after every
     * registered frame handler completed initialization.
     */
    if (can_protocol_ready &&
        can_telemetry_ready &&
        can_update_transport_ready &&
        can_loopback_diagnostic_ready &&
        can_protocol_diagnostic_ready)
    {
      can_dispatcher_ready =
          CanDispatcher_Init();
    }

    if (can_dispatcher_ready)
    {
      (void)UartConsole_Write(
          "CAN_DISPATCHER: READY\r\n"
      );
    }
    else
    {
      (void)UartConsole_Write(
          "CAN_DISPATCHER: INIT FAILED\r\n"
      );
    }
  }
  else
  {
    (void)UartConsole_Write(
        "CAN: INIT FAILED\r\n"
    );
  }

  /*
   * Complete application startup and enter the normal standby state.
   */
  if (runtime_configuration_ready &&
      hardware_profile_ready &&
      safety_input_ready &&
      output_control_ready &&
      PwmControl_IsReady() &&
      analog_monitor_ready)
  {
    (void)SystemStateMachine_HandleEvent(
        SYSTEM_EVENT_INITIALIZATION_COMPLETE
    );
  }
  else
  {
    (void)UartConsole_Write(
        "STARTUP: HELD state=INITIALIZING reason=REQUIRED_MODULE\r\n"
    );
  }

  /*
   * Print the captured reset source.
   */
  (void)UartConsole_Write(
      "RESET_CAUSE: "
  );

  (void)UartConsole_Write(
      ResetDiagnostics_CauseToString(
          ResetDiagnostics_GetCause()
      )
  );

  (void)UartConsole_Write(
      "\r\n"
  );

  /*
   * Initialize the UART diagnostic command interface after every module used
   * by its commands has completed its initialization attempt.
   */
  CommandHandler_Init();

  /*
   * Start the watchdog last so startup processing cannot cause an
   * unintended watchdog reset.
   */
  WatchdogManager_Init();

  const ApplicationTrialMonitorConfiguration trial_configuration =
  {
    .product_id = FIRMWARE_PRODUCT_ID,
    .release_counter = FIRMWARE_RELEASE_COUNTER,
    .store = Main_StoreConfirmedTrial,
    .context = NULL
  };

  trial_required_modules_ready =
      hardware_profile_ready &&
      safety_input_ready && output_control_ready &&
      PwmControl_IsReady() && analog_monitor_ready &&
      boot_metadata_ready && runtime_configuration_ready;

  trial_monitor_initialized = ApplicationTrialMonitor_Init(
      &trial_configuration,
#if INDUSTRIAL_RELOCATED_APPLICATION
      boot_metadata_loaded ? &startup_boot_metadata : NULL
#else
      NULL
#endif
  );

#if !INDUSTRIAL_RELOCATED_APPLICATION
  (void)boot_metadata_loaded;
#endif

  if (!trial_monitor_initialized)
  {
    (void)UartConsole_Write(
        "APPLICATION_TRIAL: INIT FAILED diagnostic=e\r\n"
    );
  }

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */

  while (1)
  {
    /*
     * Update safety and measurement modules before processing commands.
     */
    SystemMonitor_Process();
    SafetyInput_Process();
    AnalogMonitor_Process();

    /*
     * Observe physical maintenance intent before any remote or local command
     * path can request RUNNING.
     */
    Main_ProcessMaintenanceAuthorization(
        firmware_update_coordinator_initialized &&
        FirmwareUpdateCoordinator_IsReady() &&
        SignedImageVerifier_IsReady()
    );

    /*
     * Process bounded RS-485 transport and read-only Modbus RTU work.
     */
    ModbusApplication_Process();

    /*
     * Observe CAN error state before any application receive or transmit
     * processing. BUS_OFF and recovery holdoff suppress traffic locally.
     */
    CanService_Process();

    /*
     * CanDispatcher is the only application-level CAN receive-FIFO owner.
     * It receives and routes at most one frame per main-loop iteration.
     */
    CanDispatcher_Process();

    /*
     * Process diagnostic timers after attempting reception, so a valid frame
     * arriving on a timeout boundary is handled before timeout declaration.
     */
    CanLoopbackDiagnostic_Process();
    CanProtocolDiagnostic_Process();

    /*
     * Process one queued protocol response and future protocol timers.
     */
    CanProtocol_Process();

    /*
     * Retry at most one queued staging response and observe coordinator state.
     */
    CanUpdateTransport_Process();

    /*
     * Publish at most one best-effort telemetry frame after command responses.
     */
    CanTelemetry_Process();

    /*
     * Process UART diagnostic commands and report completed diagnostics.
     */
    CommandHandler_Process();

    /*
     * Apply outputs according to system state and active fault conditions.
     */
    OutputControl_Process();
    PwmControl_Process();

    /*
     * Observe counters in RAM every loop, then grant at most one high-level
     * storage operation after outputs have been enforced. Priority is fault
     * journal, staged-image work, independent NOR operation, then operating
     * counter checkpoint.
     */
    const uint32_t persistence_tick_ms = HAL_GetTick();
    SignedImageVerifier_Process();
    FirmwareUpdateCoordinator_Process(
        persistence_tick_ms
    );
    PersistentStorageScheduler_Process(
        SystemStateMachine_GetState(),
        persistence_tick_ms
    );

    /*
     * Update status indication and refresh the watchdog after one complete
     * normal application-loop iteration.
     */
    StatusIndicator_Process();
    WatchdogManager_Process();
    Main_ProcessApplicationTrial(trial_required_modules_ready);

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }

  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI|RCC_OSCILLATORTYPE_LSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */

  __disable_irq();

  while (1)
  {
  }

  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */

  (void)file;
  (void)line;

  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
