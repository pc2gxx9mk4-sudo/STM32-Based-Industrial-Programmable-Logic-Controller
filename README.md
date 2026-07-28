# STM32 Industrial Controller

A bare-metal industrial-controller firmware and four-layer PCB prototype built
around the STM32F446. The repository demonstrates fail-safe I/O control,
deterministic cooperative scheduling, CAN and Modbus communications,
persistent storage, authenticated firmware update, immutable recovery, and a
testable factory-provisioning workflow.

> [!WARNING]
> This is an engineering and learning prototype. It is not a certified PLC,
> safety controller, or production-ready industrial product. Electrical HIL,
> EMC, environmental, reliability, and regulatory validation remain required.

## Project status

**Bare-metal software freeze — 2026-07-28 (`baremetal-v1.0.0`)**

The current application uses a bounded cooperative main loop; it does not use
an RTOS. The software architecture, custom-board HAL profile, host tests,
bootloader, and build-time memory gates are frozen and verified. The
NUCLEO-F446RE was
used throughout development for safe UART, ADC, PWM, watchdog, and internal
CAN-loopback evidence. The final STM32F446VET6 PCB profile compiles and passes
static and host validation, but the assembled custom PCB has not yet completed
first-power, external-bus, field-I/O, memory, or update/recovery HIL.

A future FreeRTOS implementation will be developed separately so this branch
and its release tag remain a reproducible reference for the bare-metal design.

| Area | Implemented software | Current evidence boundary |
|---|---|---|
| Runtime and safety | State machine, interlock, faults, watchdog, safe output enforcement | Host + NUCLEO evidence; final-board HIL pending |
| I/O | 4 digital inputs, 2 low-side outputs, 2 analog inputs, 8 PWM channels | Host/static complete; protected field-I/O HIL pending |
| Communications | CAN 2.0B protocol/telemetry/update and read-only Modbus RTU | Internal loopback/host complete; external buses HIL pending |
| Persistence | SPI F-RAM configuration/history/counters and SPI NOR staging | Host/NUCLEO absent-device behavior complete; fitted-memory HIL pending |
| Update and recovery | Signed image verification, boot policy, immutable bootloader | Host/build complete; provisioned-key and power-cut HIL pending |
| Manufacturing | Deterministic factory images, manifests, inspection, programming plan | Host tooling complete; real programmer/release process pending |

## Target hardware

| Profile | MCU | Purpose | Selection |
|---|---|---|---|
| Development | STM32F446RET6, LQFP64 | NUCLEO-F446RE development and regression | `INDUSTRIAL_CUSTOM_BOARD=OFF` |
| Custom controller | STM32F446VET6, LQFP100 | Frozen four-layer PLC PCB | `INDUSTRIAL_CUSTOM_BOARD=ON` |

The custom controller provides:

- four isolated 24 V digital inputs, including one fail-safe interlock;
- two protected 24 V low-side outputs;
- one protected 0–10 V input and one protected 4–20 mA input;
- eight buffered 20 kHz PWM outputs;
- isolated CAN and isolated half-duplex RS-485;
- SPI F-RAM and SPI NOR Flash on a shared, arbitrated bus;
- USART2 diagnostic console, SWD/SWO, service input, reset, and status/fault
  indicators.

The exact LQFP100 pin and peripheral configuration is frozen in
[STM32F446VET6 Custom-Board Static HAL Configuration](docs/io/stm32f446ve-cubemx-checklist.md).
The final ordered parts are recorded in
[PLC V1 DigiKey BOM](<docs/bom/PLC_V1_Digikey_Bills Of Materials.csv>).

## Software architecture

`Core/Src/main.c` retains the generated STM32 initialization shape and delegates
all application ownership to `ApplicationRuntime`. There is no dynamic memory,
no blocking runtime delay, and no application policy in interrupts.

```mermaid
flowchart TD
    HAL["STM32 HAL and peripheral drivers"] --> MAIN["Core/Src/main.c"]
    MAIN --> RT["ApplicationRuntime"]
    RT --> SAFETY["Safety and state\ninterlock, faults, monitor"]
    RT --> IO["I/O control\nDI, ADC, outputs, PWM"]
    RT --> COMMS["Communication\nUART, CAN, Modbus"]
    RT --> STORE["Persistence\nF-RAM, NOR, scheduler"]
    RT --> UPDATE["Update and recovery\nauthentication, policy, boot"]
    SAFETY --> IO
    COMMS --> SAFETY
    COMMS --> IO
    STORE --> UPDATE
    IO --> WATCHDOG["Indicators and watchdog"]
    UPDATE --> WATCHDOG
```

### Runtime call order

Every iteration is bounded and follows this safety-oriented order:

```text
ApplicationRuntime_Process()
  -> SystemMonitor / SafetyInput / AnalogMonitor
  -> MaintenanceAuthorization
  -> ModbusApplication
  -> CanService -> CanDispatcher
  -> CAN diagnostics / protocol / update transport / telemetry
  -> CommandHandler
  -> OutputControl -> PwmControl
  -> SignedImageVerifier / FirmwareUpdateCoordinator
  -> PersistentStorageScheduler
  -> StatusIndicator -> WatchdogManager
```

Safety and measurements are sampled before remote commands. Output policy is
enforced before persistence work and before the watchdog is refreshed.

### Module ownership

| Layer | Modules | Responsibility |
|---|---|---|
| Entry and orchestration | `main`, `application_runtime`, `system_monitor` | Static MCU startup, dependency ordering, one cooperative iteration |
| Safety policy | `system_state_machine`, `safety_input`, `fault_manager`, `maintenance_authorization`, `watchdog_manager` | Legal state transitions, interlocks, fault latching, maintenance inhibit, liveness |
| Process I/O | `digital_input_bank`, `analog_input_bank`, `analog_monitor`, `digital_output_bank`, `output_control`, `pwm_control` | Filtering, validity, calibration, requested/applied separation, immediate safe-off |
| CAN | `can_service`, `can_dispatcher`, `can_protocol`, `can_control_lease`, `can_telemetry`, `can_update_transport` | HAL transport, single RX owner, protocol state, exclusive control lease, telemetry and update framing |
| RS-485 | `rs485_service`, `modbus_rtu_server`, `modbus_register_map`, `modbus_application` | Half-duplex transport and read-only Modbus server |
| Persistence | `storage_spi_bus`, `fram_device`, `nor_flash_device`, persistent stores, `persistent_storage_scheduler` | Shared SPI ownership, versioned records, journals, staged images, bounded writes |
| Trust and recovery | `signed_image_verifier`, `firmware_update_coordinator`, `boot_policy`, `bootloader_executor`, `application_trial_monitor` | Signature verification, update authorization, anti-rollback state, install/trial/recovery |
| Tools | `tools/can_update`, `tools/factory_provision`, `tools/firmware` | Host update client, deterministic factory package generation/inspection, ELF layout checks |

The principal CAN receive path is intentionally unique:

```text
CAN1 / HAL RX FIFO
  -> CanService
  -> CanDispatcher                 (only FIFO consumer)
      -> CanProtocol
          -> CanControlLease
          -> state machine / PWM / outputs
      -> CanUpdateTransport
      -> safe diagnostic observers
  -> bounded response queues
  -> CanService TX
```

### Safety invariants

- Boot and initialization leave requested duty, applied duty, timer compare,
  low-side commands, and driver enable in their safe states.
- Fault, interlock trip, control release, lease timeout, or departure from
  `RUNNING` invokes synchronous safe-off; it never waits for a later ramp tick.
- PWM ramping remains non-blocking during normal operation.
- Remote state-changing commands require a valid CAN control lease.
- Modbus is read-only and cannot bypass CAN ownership.
- Diagnostic suites do not automatically enter `RUNNING`, clear real faults,
  or command nonzero outputs.
- F-RAM/NOR absence, invalid identity, CRC failure, invalid signature, and
  interrupted persistent writes fail closed.
- The watchdog is refreshed only after the bounded application work completes.

## Repository layout

```text
firmware/Industrial_Controller/
  Core/                 Shared STM32 HAL startup and interrupt integration
  Drivers/              STM32CubeF4 HAL and CMSIS
  app/                   Hardware-independent policies and application modules
  services/              UART, CAN, RS-485, F-RAM, NOR, and shared SPI adapters
  security/              SHA-256 and vendored Monocypher verification code
  bootloader/            Immutable 64 KiB recovery bootloader target
  tests/host/            Native unit, integration, structural, and negative tests
  cmake/                 ARM toolchain and STM32CubeMX integration
tools/
  can_update/            Host-side CAN firmware update client
  factory_provision/     Offline package builder and independent inspector
  firmware/              ELF partition/vector validation
docs/
  requirements/          Requirement baselines
  design/                Architecture and module design records
  protocols/             Wire formats and memory formats
  io/                    Package-specific pin and peripheral audits
  test-plans/            Requirement-linked test matrices
  test-results/          Commands, actual output, and evidence boundaries
  decisions/             Engineering decisions and rejected alternatives
  bom/                   Frozen procurement list
```

## Build

Requirements: CMake 3.22 or newer, Ninja, and `arm-none-eabi-gcc`.

### NUCLEO direct application

```bash
cd firmware/Industrial_Controller
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug \
  -DINDUSTRIAL_CUSTOM_BOARD=OFF \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00080000
cmake --build build --clean-first
```

### Custom-board direct application

Use the same command with `-DINDUSTRIAL_CUSTOM_BOARD=ON`. Direct images occupy
the full 512 KiB application region beginning at `0x08000000` and are intended
for development/bring-up only.

### Relocated production application

```bash
cmake -S . -B build-relocated -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DINDUSTRIAL_CUSTOM_BOARD=ON \
  -DINDUSTRIAL_RELOCATED_APPLICATION=ON \
  -DSTM32_FLASH_ORIGIN=0x08010000 \
  -DSTM32_FLASH_LENGTH=0x00070000
cmake --build build-relocated --clean-first
```

### Immutable bootloader

```bash
cmake -S bootloader -B build-bootloader -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DINDUSTRIAL_CUSTOM_BOARD=ON \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00010000 \
  -DSTM32_LINKER_SCRIPT="$PWD/STM32F446XX_FLASH.ld"
cmake --build build-bootloader --clean-first
```

| Image | Flash range | Purpose |
|---|---|---|
| Bootloader | `0x08000000`–`0x0800FFFF` | Immutable authenticate/install/recovery owner |
| Relocated application | `0x08010000`–`0x0807FFFF` | Production application and vector table |
| Direct application | `0x08000000`–`0x0807FFFF` | Development-only standalone image |

Direct and bootloader/relocated images are alternative deployment models; do
not program a direct application over an installed production bootloader.

## Tests

Run the complete native regression without target hardware:

```bash
cmake -S firmware/Industrial_Controller/tests/host \
  -B /tmp/industrial-controller-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/industrial-controller-host --clean-first
ctest --test-dir /tmp/industrial-controller-host --output-on-failure

PYTHONPATH=tools/factory_provision \
python3 -m unittest discover \
  -s tools/factory_provision/tests \
  -t tools/factory_provision -v
```

The freeze gate additionally clean-builds direct, relocated, and bootloader
images for both MCU profiles and runs `tools/firmware/check_elf_layout.py` on
all six ELFs. See [test results](docs/test-results/) for exact commands,
measured sizes, hashes, PASS/FAIL states, and tests that remain HIL-only.

## Protocol and engineering documentation

- [System status](docs/project-status.md)
- [Development workflow](docs/development-workflow.md)
- [Roadmap](docs/roadmap.md)
- [CAN protocol 1.0](docs/can-protocol.md)
- [Modbus register map](docs/modbus-register-map.md)
- [F-RAM memory map](docs/fram-memory-map.md)
- [Custom-board pin configuration](docs/io/stm32f446ve-cubemx-checklist.md)
- [Bare-metal runtime design](docs/design/application-runtime.md)
- [Factory provisioning design](docs/design/factory-provisioning.md)
- [Current BOM and assembly notes](docs/bom.md)

## Git history

Development follows `feature/* -> integration/io-platform -> main` with
non-fast-forward merges. Feature branches are retained so requirements,
implementation, tests, target evidence, and integration gates remain visible
in the graph. Major integrated milestones include:

| Domain | Preserved feature branches | Integration merge(s) |
|---|---|---|
| CAN control and telemetry | `feature/can-control-lease`, `feature/can-telemetry`, `feature/external-can-interface` | `0dd43c6`, `6fafaf5`, `bd5ca1f` |
| I/O platform | `feature/io-pwm-allocation`, `feature/digital-input-bank`, `feature/digital-output-bank`, `feature/analog-input-platform` | `286a9d7`, `1ed51a3`, `4d96bfe`, `f1ae235` |
| Modbus and storage | `feature/rs485-modbus-rtu`, F-RAM/NOR and persistent-storage branches | `4b71c93`, `9e7ebcf`, `bb2716e`, `13f5e1f`, `82b504e`, `bea0503` |
| Update and trust | coordinator, CAN transport/client, signed-image and boot-policy branches | `a95ca8f`, `2353ec5`, `045d56f`, `0dfe753`, `64f7974` |
| Recovery and operations | `feature/bootloader-recovery`, `feature/maintenance-authorization`, `feature/runtime-configuration` | `89e1d10`, `44e9529`, `2634294` |
| Manufacturing | `feature/factory-provisioning` | `e630a1f` |
| Platform finalization | `feature/custom-board-profile`, `feature/application-runtime`, `feature/baremetal-freeze` | `83192fe`, `2fdfc84`, `bc7e2a3` |

Use the following command to inspect the complete portfolio history:

```bash
git log --oneline --graph --decorate --all
```

## Engineering boundary

The repository provides traceable prototype firmware and design evidence, not
a declaration of functional safety or industrial certification. Before field
use, independently review the schematic and layout, complete current-limited
bring-up with loads disconnected, validate all protected interfaces and
safe-output paths, perform power-interruption and communication-fault tests,
and complete the required EMC, environmental, reliability, and regulatory
processes.
