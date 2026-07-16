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
#include "iwdg.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include "analog_monitor.h"
#include "can_dispatcher.h"
#include "can_loopback_diagnostic.h"
#include "can_protocol.h"
#include "can_service.h"
#include "command_handler.h"
#include "fault_history.h"
#include "fault_manager.h"
#include "output_control.h"
#include "pwm_control.h"
#include "reset_diagnostics.h"
#include "safety_input.h"
#include "status_indicator.h"
#include "system_monitor.h"
#include "system_state_machine.h"
#include "uart_console.h"
#include "watchdog_manager.h"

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

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */

  bool can_loopback_diagnostic_ready;
  bool can_service_ready;
  bool can_protocol_ready = false;
  bool can_dispatcher_ready = false;

  /*
   * Capture the reset source before application initialization changes
   * the reset diagnostic flags.
   */
  ResetDiagnostics_CaptureAndClear();

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /*
   * Reset all peripherals, initialize the Flash interface, and configure
   * the SysTick time base.
   */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock. */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals. */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_CAN1_Init();
  MX_ADC1_Init();
  MX_TIM1_Init();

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
  OutputControl_Init();

  /*
   * Initialize input-monitoring and diagnostic modules.
   */
  SafetyInput_Init();
  AnalogMonitor_Init();
  SystemMonitor_Init();
  StatusIndicator_Init();

  /*
   * TIM1 was configured by MX_TIM1_Init().
   *
   * Start PWM only after the state machine and fault manager are ready.
   * The timer compare register is forced to zero before the channel starts.
   */
  if (!PwmControl_Init())
  {
    (void)UartConsole_Write(
        "PWM: INIT FAILED\r\n"
    );
  }
  else
  {
    (void)UartConsole_Write(
        "PWM: READY frequency=20kHz\r\n"
    );
  }

  /*
   * Initialize the loopback diagnostic before starting the CAN service.
   *
   * This allows the UART diagnostic command to distinguish between an
   * uninitialized diagnostic module and an unavailable CAN transport.
   */
  can_loopback_diagnostic_ready =
      CanLoopbackDiagnostic_Init();

  if (!can_loopback_diagnostic_ready)
  {
    (void)UartConsole_Write(
        "CAN_DIAGNOSTIC: INIT FAILED\r\n"
    );
  }

  /*
   * Start the CAN transport service after CubeMX peripheral initialization.
   *
   * The current prototype uses CAN internal-loopback mode. External bus
   * communication still requires normal CAN mode and a physical transceiver.
   */
  can_service_ready =
      CanService_Init();

  if (can_service_ready)
  {
    (void)UartConsole_Write(
        "CAN: READY mode=LOOPBACK bitrate=500k\r\n"
    );

    /*
     * Initialize the application protocol only after the CAN transport has
     * successfully started.
     */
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

    /*
     * The dispatcher becomes the sole CAN receive-FIFO owner only when all
     * frame handlers required by the current application are initialized.
     */
    if (can_protocol_ready &&
        can_loopback_diagnostic_ready)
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
   *
   * Communication modules may read the state only after this transition,
   * because the main processing loop has not started yet.
   */
  (void)SystemStateMachine_HandleEvent(
      SYSTEM_EVENT_INITIALIZATION_COMPLETE
  );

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
   * Initialize the UART diagnostic command interface after all modules used
   * by its commands have completed their initialization attempts.
   */
  CommandHandler_Init();

  /*
   * Start the watchdog last so startup processing cannot cause an
   * unintended watchdog reset.
   */
  WatchdogManager_Init();

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */

  while (1)
  {
    /*
     * Update safety and measurement modules before processing commands.
     *
     * This ensures command validation and status responses observe the most
     * recent available monitoring state.
     */
    SystemMonitor_Process();
    SafetyInput_Process();
    AnalogMonitor_Process();

    /*
     * CanDispatcher is the only application-level CAN receive-FIFO owner.
     *
     * It receives and routes at most one frame during each loop iteration.
     */
    CanDispatcher_Process();

    /*
     * Process the loopback diagnostic timeout after attempting reception.
     *
     * Reception is evaluated first so a valid frame arriving at the timeout
     * boundary is handled before the diagnostic is declared timed out.
     */
    CanLoopbackDiagnostic_Process();

    /*
     * Process queued protocol responses and future protocol timers.
     *
     * This function does not directly read the CAN receive FIFO.
     */
    CanProtocol_Process();

    /*
     * Process diagnostic UART commands and report newly completed CAN
     * diagnostic results.
     */
    CommandHandler_Process();

    /*
     * Apply digital and PWM outputs according to the current state and
     * active fault conditions.
     */
    OutputControl_Process();
    PwmControl_Process();

    /*
     * Update status indication and refresh the watchdog only after one
     * complete normal application-loop iteration.
     */
    StatusIndicator_Process();
    WatchdogManager_Process();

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

  /**
   * Configure the main internal regulator output voltage.
   */
  __HAL_RCC_PWR_CLK_ENABLE();

  __HAL_PWR_VOLTAGESCALING_CONFIG(
      PWR_REGULATOR_VOLTAGE_SCALE3
  );

  /**
   * Initialize the HSI, LSI, and PLL oscillators.
   */
  RCC_OscInitStruct.OscillatorType =
      RCC_OSCILLATORTYPE_HSI |
      RCC_OSCILLATORTYPE_LSI;

  RCC_OscInitStruct.HSIState =
      RCC_HSI_ON;

  RCC_OscInitStruct.HSICalibrationValue =
      RCC_HSICALIBRATION_DEFAULT;

  RCC_OscInitStruct.LSIState =
      RCC_LSI_ON;

  RCC_OscInitStruct.PLL.PLLState =
      RCC_PLL_ON;

  RCC_OscInitStruct.PLL.PLLSource =
      RCC_PLLSOURCE_HSI;

  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;

  if (HAL_RCC_OscConfig(
          &RCC_OscInitStruct
      ) != HAL_OK)
  {
    Error_Handler();
  }

  /**
   * Configure the CPU, AHB, APB1, and APB2 clocks.
   */
  RCC_ClkInitStruct.ClockType =
      RCC_CLOCKTYPE_HCLK |
      RCC_CLOCKTYPE_SYSCLK |
      RCC_CLOCKTYPE_PCLK1 |
      RCC_CLOCKTYPE_PCLK2;

  RCC_ClkInitStruct.SYSCLKSource =
      RCC_SYSCLKSOURCE_PLLCLK;

  RCC_ClkInitStruct.AHBCLKDivider =
      RCC_SYSCLK_DIV1;

  RCC_ClkInitStruct.APB1CLKDivider =
      RCC_HCLK_DIV2;

  RCC_ClkInitStruct.APB2CLKDivider =
      RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(
          &RCC_ClkInitStruct,
          FLASH_LATENCY_2
      ) != HAL_OK)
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
  * @brief Reports the source file and line where an assertion failed.
  * @param file Pointer to the source-file name.
  * @param line Source-code line number.
  * @retval None
  */
void assert_failed(
    uint8_t *file,
    uint32_t line
)
{
  /* USER CODE BEGIN 6 */

  (void)file;
  (void)line;

  /* USER CODE END 6 */
}

#endif /* USE_FULL_ASSERT */