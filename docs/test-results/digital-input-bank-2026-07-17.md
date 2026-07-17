# Digital Input Bank Test Results — 2026-07-17

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-17 16:18 EDT |
| Branch | `feature/digital-input-bank` |
| Tested commit | `731638bf94e97671e0e8e64d485994d3e92171d7` |
| Working-tree exception | Untracked `AGENTS.md`; intentionally excluded |
| Board | NUCLEO-F446RE |
| MCU | STM32F446RET6, device ID `0x10006421`, Rev A, 512 KiB Flash |
| Debug probe | ST-LINK V2J47M34, VID:PID 0483:374B |
| Target voltage | 3.24 V observed |
| CAN profile | CAN1 internal loopback, 500 kbit/s |
| UART | USART2 ST-Link VCP, `/dev/cu.usbmodem1403`, 115200 bit/s |
| ARM compiler | Arm GNU Toolchain 15.2.Rel1, GCC 15.2.1 |
| Host compiler | Apple Clang 17.0.0 |
| CMake / Ninja | CMake 4.4.0 / Ninja 1.13.2 |
| OpenOCD | 0.12.0 |
| ELF SHA-256 | `48fe8e0ef23af5fddfa50a3371b095afae11bfc59f4600d5d3bd06601c0920ce` |

## Build and Static Verification

Commands:

```bash
git diff --check

cd firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
arm-none-eabi-size build/Industrial_Controller.elf
```

Actual result:

```text
[55/55] Linking C executable Industrial_Controller.elf
Memory region         Used Size  Region Size  %age Used
RAM                       3624 B       128 KB      2.76%
FLASH                    56836 B       512 KB     10.84%
text=56724 data=100 bss=3524
```

Result: **PASS**. No compiler warning or whitespace error was observed.

Static inspection also passed:

- `.ioc`, generated `Core/Src/gpio.c`, and generated `Core/Inc/main.h` have no
  feature diff.
- Application code contains no PC0–PC3 reads or configuration.
- The input-bank implementation contains no heap call, `HAL_Delay()`, EXTI
  business logic, or direct `FaultManager` dependency.
- `SafetyInput`, not the reusable bank, owns safety-fault activation.
- `CanDispatcher` remains the sole application caller of
  `CanService_TryReceive()`.

## Host Tests

Commands:

```bash
cd firmware/Industrial_Controller
rm -rf build-host
cmake -S tests/host -B build-host -G Ninja
cmake --build build-host
ctest --test-dir build-host --output-on-failure -V
```

Actual summaries:

```text
pwm_control_host_test:          assertions=317 failures=0
digital_input_bank_host_test:  assertions=183 failures=0
safety_input_host_test:         assertions=67 failures=0
can_telemetry_host_test:       assertions=129 failures=0
can_service_host_test:         assertions=148 failures=0
can_protocol_host_test:        assertions=163 failures=0
100% tests passed, 0 tests failed out of 6
```

Total: **1007 assertions, 0 failures — PASS**.

The 183 bank assertions cover invalid configuration, initial sampling and
failure, active-high/active-low boundary timing, bounce, asymmetric timing,
four-channel independence, runtime invalidation and stable recovery, recovery
restart, tick wraparound, bounded snapshots, and counter saturation. The 67
safety-adapter assertions cover unavailable fail-safe state, released startup,
the exact 30 ms activation boundary, bounce, latched release, and preservation
of an existing fault.

## Target Identification, Flash, and Verify

Identification result:

```text
STLINK V2J47M34 (API v2) VID:PID 0483:374B
Target voltage: approximately 3.24 V
device id = 0x10006421
flash size = 512 KiB
STM32F446 - Rev: A
```

Flash command:

```bash
openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

Actual result:

```text
** Programming Finished **
** Verify Started **
** Verified OK **
** Resetting Target **
```

Result: **PASS**.

## UART and Internal-Loopback Verification

UART command:

```bash
picocom --baud 115200 /dev/cu.usbmodem1403
```

The captured command transcript is preserved in
`docs/test-results/evidence/digital-input-bank-uart-2026-07-17.txt`.

Startup output after a controlled reset:

```text
BOOT: Industrial Controller initialized
DIGITAL_INPUTS: READY profile=DEV_PC13 channels=1
PWM: READY channels=4 frequency=20kHz
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_DISPATCHER: READY
RESET_CAUSE: SOFTWARE_RESET
STATE: STANDBY
FAULT: NONE
```

Read-only `i` result with the NUCLEO B1 button released:

```text
DIGITAL_INPUTS: ready=YES count=1 valid_mask=0x01 active_mask=0x00
DI0: valid=1 level=1 raw=0 candidate=0 active=0 on=0 off=0 failures=0 recoveries=0
```

Raw internal loopback:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=1 ms
```

The first `g` attempt was made after extended observation. The unconnected PA0
prototype analog input had correctly latched a real undervoltage fault:

```text
CAN_PROTOCOL_TEST: PRECONDITION FAILED
STATE: FAULT
FAULT: ANALOG_UNDERVOLTAGE
```

No fault-clear command was issued. The board was reset, as permitted for this
development setup, and the diagnostic was started inside the normal analog
fault-confirmation window:

```text
CAN_PROTOCOL_TEST: STARTED tests=25
CAN_PROTOCOL_TEST: PASS tests=25/25 duration=167 ms
```

Read-only checks immediately after the protocol suite:

```text
STATE: STANDBY
FAULT: NONE
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=1130 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

Result: **PASS** for DIN-REG-003 through DIN-REG-006. The diagnostic did not
enter RUNNING, clear a fault, or request nonzero PWM. The rejected first run is
positive evidence that the real safety precondition was not bypassed.

## Deferred Hardware Tests

DIN-HIL-001 through DIN-HIL-008 remain **HIL REQUIRED** or **HARDWARE
REQUIRED**. No current test validates ISO1212 receiver thresholds, 24 V field
wiring, PC0–PC3, channel-to-channel isolation, surge/ESD/EFT behavior, or
physical interlock safe-off timing. Those claims require the future reviewed
custom PCB and controlled fixtures.

## Overall Result

Software, current PC13 adapter integration, clean ARM build, flash/verify,
read-only UART diagnostics, and safe internal-loopback regression: **PASS**.

Future four-channel protected input hardware: **NOT RUN — HIL REQUIRED**.

## Integration Regression

The verified feature was merged with `--no-ff` into `integration/io-platform`
at `1ed51a3`. A second clean ARM build on the merge commit produced the same
56,836-byte Flash and 3,624-byte RAM result without warnings. All six host
executables passed again. The feature branch was preserved, `main` was not
modified, and no target reflash was needed because the merge commit contains
the same firmware tree as the target-tested feature commit.
