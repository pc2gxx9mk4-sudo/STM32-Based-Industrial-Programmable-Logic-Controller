# Digital Output Bank Test Result — 2026-07-17

## Result Summary

Result: PASS for the implemented software and current-board zero-output
regression. Future protected 24 V driver tests remain HIL REQUIRED.

The target diagnostic did not enter RUNNING, request an active digital output,
set nonzero PWM, or clear a real fault.

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-17 17:57 EDT |
| Branch | `feature/digital-output-bank` |
| Tested feature tip | `96e22d8e88793b9a23ed39fd075a4f70477ef952` |
| Parent | `integration/io-platform` at `51d02a6` |
| Working tree | Feature commits plus only untracked `AGENTS.md`; result documents not yet committed |
| Board | NUCLEO-F446RE |
| MCU | STM32F446RET6, device ID `0x10006421`, 512 KiB Flash |
| ST-Link | V2J47M34, serial `0670FF575380535067143052` |
| Target voltage | Approximately 3.24 V |
| UART | `/dev/cu.usbmodem1403`, 115200 8-N-1 |
| CMake | 4.4.0 |
| Ninja | 1.13.2 |
| ARM compiler | GNU Arm 15.2.1 |
| Host compiler | AppleClang 17.0.0 |
| OpenOCD | 0.12.0 |

## Source and Architecture Checks

Commands:

```text
git diff --check
rg -n "CanService_TryReceive\(" firmware/Industrial_Controller
rg -n "PB4|PB6|PB7|GPIO_PIN_4|GPIO_PIN_6|GPIO_PIN_7" \
  firmware/Industrial_Controller/Core \
  firmware/Industrial_Controller/app \
  firmware/Industrial_Controller/services \
  firmware/Industrial_Controller/Industrial_Controller.ioc
git diff -- firmware/Industrial_Controller/Core/Src/gpio.c \
  firmware/Industrial_Controller/Industrial_Controller.ioc
```

Actual result:

- `git diff --check` produced no errors.
- `CanService_TryReceive()` has one application caller:
  `app/src/can_dispatcher.c`; service unit tests call it only to test the
  service API.
- No PB4/PB6/PB7 future-output application or `.ioc` configuration was added.
  Existing generated TIM8 PC6/PC7 references are unrelated to future PB6/PB7.
- `gpio.c` and `Industrial_Controller.ioc` had no changes.
- The generic bank has no HAL, state-machine, fault-manager, heap, delay, or
  ISR dependency. The PB5 adapter owns board and system policy.

Result: PASS for DOUT-BLD-001 and DOUT-BLD-003 through DOUT-BLD-006.

## Host Unit and Integration Tests

Commands:

```text
cmake -S tests/host -B build-host-digital-output -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host-digital-output
ctest --test-dir build-host-digital-output --output-on-failure
ctest --test-dir build-host-digital-output -V
```

Actual result:

```text
1/9 pwm_control_host_test             Passed  assertions=324 failures=0
2/9 digital_input_bank_host_test      Passed  assertions=183 failures=0
3/9 safety_input_host_test            Passed  assertions=67 failures=0
4/9 digital_output_bank_host_test     Passed  assertions=256 failures=0
5/9 output_control_host_test          Passed  assertions=62 failures=0
6/9 fault_manager_output_host_test    Passed  assertions=22 failures=0
7/9 can_telemetry_host_test           Passed  assertions=129 failures=0
8/9 can_service_host_test             Passed  assertions=148 failures=0
9/9 can_protocol_host_test            Passed  assertions=164 failures=0

100% tests passed, 0 tests failed out of 9
Total assertions: 1,355; failures: 0
```

Coverage included invalid configuration, initialization safe ordering,
two-channel independent updates, requested/applied separation, permission
gating, write and driver-enable rollback, driver-fault/read-failure handling,
no-request driver disable, idempotence, tick wraparound, saturated counters,
PB5 adapter behavior, output-fault clear gating, CAN fault mapping, and STOP or
critical-fault safe-off calls before state publication.

Result: PASS for DOUT-HOST-001 through DOUT-HOST-020, DOUT-SAFE-001 through
DOUT-SAFE-009, and DOUT-REG-001 through DOUT-REG-002.

## Clean ARM Build

Command:

```text
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Actual result:

```text
[56/56] Linking C executable Industrial_Controller.elf
Memory region         Used Size  Region Size  %age Used
RAM                       3704 B       128 KB      2.83%
FLASH                    60800 B       512 KB     11.60%
```

No compiler warning or error was observed. Result: PASS for DOUT-BLD-002.

## Target Identification and Flash

Identification evidence:

```text
USB Product Name: STM32 STLink
USB Vendor Name: STMicroelectronics
USB Serial Number: 0670FF575380535067143052
STLINK V2J47M34 (API v2) VID:PID 0483:374B
Target voltage: approximately 3.24 V
Cortex-M4 r0p1 processor detected
```

Flash command:

```text
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

Actual result:

```text
device id = 0x10006421
flash size = 512 KiB
** Programming Finished **
** Verified OK **
** Resetting Target **
```

Result: PASS.

## UART Zero-Output Regression

UART command:

```text
picocom --baud 115200 /dev/cu.usbmodem1403
```

Actual startup output after reset:

```text
BOOT: Industrial Controller initialized
DIGITAL_INPUTS: READY profile=DEV_PC13 channels=1
DIGITAL_OUTPUTS: READY profile=DEV_PB5 channels=1
PWM: READY channels=4 frequency=20kHz
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_DISPATCHER: READY
RESET_CAUSE: SOFTWARE_RESET
STATE: STANDBY
FAULT: NONE
```

Actual read-only `o` output:

```text
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=1 reason=INITIALIZATION
DO0: requested=0 applied=0 on=0 off=0 failures=0
```

Actual read-only `v` output:

```text
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=386 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
PA8: mode=0 af=0 TIM1_clock=0
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

Result: PASS for DOUT-REG-003, DOUT-REG-004, and the zero-output portion of
DOUT-REG-006.

## CAN Regression with Required Reset Boundary

The raw diagnostic was run, the MCU was reset through OpenOCD, and the protocol
diagnostic was then run from the new STANDBY boot.

Actual raw-loopback output:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=1 ms
```

Reset command:

```text
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "init; reset run; shutdown"
```

Actual safe protocol output after reset:

```text
STATE: STANDBY
FAULT: NONE
CAN_PROTOCOL_TEST: STARTED tests=25
CAN_PROTOCOL_TEST: PASS tests=25/25 duration=168 ms
STATE: STANDBY
FAULT: NONE
```

The subsequent `o` and `v` snapshots retained PB5, requested/applied values,
and all four CCR registers at zero. Result: PASS for DOUT-REG-005 and
DOUT-REG-006.

## Real Fault Safe-Off Observation

With the prototype PA0 input not conditioned to an in-range voltage, a later
real fault was observed. It was not injected and was not cleared:

```text
FAULT: ANALOG_UNDERVOLTAGE
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=442 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
DO0: requested=0 applied=0 on=0 off=0 failures=0
```

This target observation verifies that the fault transition invoked the explicit
digital-output critical-fault safe-off path. It does not measure physical
shutdown latency.

## Remaining Hardware Validation

DOUT-HIL-001 through DOUT-HIL-010 were not run because the DRV8803 circuit,
future PB4/PB6/PB7 CubeMX profile, protected 24 V supply, loads, second hardware
node, and controlled fault fixtures do not exist. They remain HIL REQUIRED or
HARDWARE REQUIRED and are not claimed as PASS.

No CubeMX change is required for the current software profile. When the future
driver hardware is available, the user must generate PB4 EXTI, PB5 safe global
enable, and PB6/PB7 output configuration in CubeMX before the future board
adapter is implemented.

## Integration Verification

The preserved feature branch was merged with `--no-ff` into
`integration/io-platform`:

```text
4d96bfe merge: integrate digital output bank
```

The merged integration tree completed a second clean ARM configure/build with
the same 60,800-byte Flash and 3,704-byte RAM result and no observed compiler
warnings. A fresh host configure/build then passed 9/9 CTest executables with
no failures. The target was not reflashed because the merge tree is identical
to the already flashed feature tree.

`main` was not modified.
