#!/usr/bin/env python3
"""Structural regression tests for the CubeMX/application boundary."""

from pathlib import Path
import re
import unittest


FIRMWARE_ROOT = Path(__file__).resolve().parents[2]
MAIN_SOURCE = FIRMWARE_ROOT / "Core" / "Src" / "main.c"
RUNTIME_SOURCE = FIRMWARE_ROOT / "app" / "src" / "application_runtime.c"
CMAKE_SOURCE = FIRMWARE_ROOT / "CMakeLists.txt"


class ApplicationRuntimeStructureTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.main_source = MAIN_SOURCE.read_text(encoding="utf-8")
        cls.runtime_source = RUNTIME_SOURCE.read_text(encoding="utf-8")

    def test_main_is_cubemx_shaped(self) -> None:
        self.assertLessEqual(len(self.main_source.splitlines()), 450)
        self.assertEqual(
            self.main_source.count('#include "application_runtime.h"'), 1
        )
        self.assertEqual(
            self.main_source.count("ApplicationRuntime_CaptureResetCause();"),
            1,
        )
        self.assertEqual(
            self.main_source.count("ApplicationRuntime_Init()"), 1
        )
        self.assertEqual(
            self.main_source.count("ApplicationRuntime_Process();"), 1
        )
        self.assertNotRegex(
            self.main_source,
            r"\b(SystemStateMachine|FaultManager|CanService|"
            r"OutputControl|PwmControl|AnalogMonitor)_",
        )

        begin_regions = re.findall(
            r"/\* USER CODE BEGIN ([^*]+?) \*/", self.main_source
        )
        end_regions = re.findall(
            r"/\* USER CODE END ([^*]+?) \*/", self.main_source
        )
        self.assertEqual(begin_regions, end_regions)

    def test_main_initialization_order_is_frozen(self) -> None:
        ordered_tokens = [
            "ApplicationRuntime_CaptureResetCause();",
            "HAL_Init();",
            "SystemClock_Config();",
            "MX_GPIO_Init();",
            "MX_DMA_Init();",
            "MX_USART2_UART_Init();",
            "MX_CAN1_Init();",
            "MX_ADC1_Init();",
            "MX_TIM8_Init();",
            "MX_TIM1_Init();",
            "MX_USART3_UART_Init();",
            "MX_TIM2_Init();",
            "MX_SPI2_Init();",
            "ApplicationRuntime_Init()",
            "while (1)",
            "ApplicationRuntime_Process();",
        ]
        positions = [self.main_source.index(token) for token in ordered_tokens]
        self.assertEqual(positions, sorted(positions))

    def test_runtime_process_order_is_frozen(self) -> None:
        process_source = self.runtime_source.split(
            "void ApplicationRuntime_Process(void)", maxsplit=1
        )[1]
        ordered_tokens = [
            "if (!runtime_context.initialized)",
            "SystemMonitor_Process();",
            "SafetyInput_Process();",
            "AnalogMonitor_Process();",
            "ApplicationRuntime_ProcessMaintenanceAuthorization();",
            "ModbusApplication_Process();",
            "CanService_Process();",
            "CanDispatcher_Process();",
            "CanLoopbackDiagnostic_Process();",
            "CanProtocolDiagnostic_Process();",
            "CanProtocol_Process();",
            "CanUpdateTransport_Process();",
            "CanTelemetry_Process();",
            "CommandHandler_Process();",
            "OutputControl_Process();",
            "PwmControl_Process();",
            "SignedImageVerifier_Process();",
            "FirmwareUpdateCoordinator_Process(persistence_tick_ms);",
            "PersistentStorageScheduler_Process(",
            "StatusIndicator_Process();",
            "WatchdogManager_Process();",
            "ApplicationRuntime_ProcessApplicationTrial();",
        ]
        positions = [process_source.index(token) for token in ordered_tokens]
        self.assertEqual(positions, sorted(positions))

    def test_runtime_guards_and_build_membership(self) -> None:
        init_source = self.runtime_source.split(
            "bool ApplicationRuntime_Init(void)", maxsplit=1
        )[1].split("void ApplicationRuntime_Process(void)", maxsplit=1)[0]
        self.assertIn("if (runtime_context.initialized)", init_source)
        self.assertIn("if (!runtime_context.reset_cause_captured)", init_source)
        self.assertIn("runtime_context.initialized = true;", init_source)
        self.assertIn(
            "app/src/application_runtime.c",
            CMAKE_SOURCE.read_text(encoding="utf-8"),
        )

    def test_dispatcher_remains_only_can_rx_caller(self) -> None:
        callers: list[Path] = []
        call_pattern = re.compile(r"\bCanService_TryReceive\s*\(")

        for source_root in (
            FIRMWARE_ROOT / "app" / "src",
            FIRMWARE_ROOT / "services" / "src",
        ):
            for source_path in source_root.glob("*.c"):
                if source_path.name == "can_service.c":
                    continue
                if call_pattern.search(source_path.read_text(encoding="utf-8")):
                    callers.append(source_path.relative_to(FIRMWARE_ROOT))

        self.assertEqual(callers, [Path("app/src/can_dispatcher.c")])


if __name__ == "__main__":
    unittest.main()
