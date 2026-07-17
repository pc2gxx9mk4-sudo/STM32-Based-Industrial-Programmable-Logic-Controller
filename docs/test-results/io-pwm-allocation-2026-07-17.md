# I/O and Multi-Channel PWM Verification — 2026-07-17

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-17 12:38 EDT |
| Branch | `feature/io-pwm-allocation` |
| Tested content | Implementation `f293fea`; host tests `0124b19` |
| Board | NUCLEO-F446RE development board with user-reported damaged PA8 |
| MCU | STM32F446RET6; OpenOCD device ID `0x10006421` |
| Debug probe | ST-LINK V2J47M34, VID:PID `0483:374B` |
| Target voltage | 3.238–3.243 V reported by OpenOCD |
| UART | `/dev/cu.usbmodem1403`, 115200 baud |
| CubeMX | 6.16.1, database 6.0.161 |
| STM32Cube firmware | STM32Cube FW_F4 V1.28.3 |
| ARM compiler | arm-none-eabi-gcc 15.2.1 |
| Host compiler | AppleClang 17.0.0 |
| CMake / Ninja | CMake 4.4.0 / Ninja 1.13.2 |

No command in this verification entered RUNNING, cleared a fault, or requested
nonzero PWM. No claim is made for a physical waveform, output-driver circuit,
or loaded safe-off latency.

## CubeMX and Generated-Code Review

Result: PASS WITH RECORDED METADATA OBSERVATION

Reviewed generated configuration and sources establish:

- TIM8 PWM CH1–CH4 on PC6–PC9, AF3;
- prescaler 0, ARR 4199, PWM mode 1, pulse 0;
- TIM1 disabled and no PA8 GPIO/alternate-function assignment;
- `OUTPUT_ENABLE` moved to PB5, active-high GPIO initialized Low;
- `main.c` calls `MX_TIM8_Init()` and no generated `MX_TIM1_Init()` exists;
- USART2, CAN1 loopback, ADC1, safety input, SWD, and clock settings remain in
  their reviewed allocation.

CubeMX retained the obsolete text `MX_TIM1_Init` in
`ProjectManager.functionlistsort`. The actual peripheral list, pin signals,
generated timer declaration, and startup call all use TIM8. Per project rules,
the `.ioc` metadata was not hand-edited; it shall be checked during the next
user-driven CubeMX generation.

The CubeMX conflict-check UI output was not captured, so test IO-PWM-T-003
remains NOT RUN rather than being inferred from generated code.

## Host Unit Tests

Commands:

```text
cmake -S tests/host -B tests/host/build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build tests/host/build
ctest --test-dir tests/host/build --output-on-failure
tests/host/build/pwm_control_host_test
```

Actual output:

```text
1/1 Test #1: pwm_control_host_test ............   Passed    0.15 sec
100% tests passed, 0 tests failed out of 1

PASS partial initialization failure
PASS initialization and snapshot
PASS independent ramp and compatibility
PASS invalid request isolation
PASS immediate safe-off paths
PASS process fault defense
PASS tick wraparound
PASS missing timer instance fails safe
SUMMARY assertions=317 failures=0
```

Result: PASS

Coverage includes complete-bank start failure, all-zero startup, indexed duty
isolation, four independent ramps, CAN protocol channel-0 compatibility,
invalid channel/duty rejection, direct safe-off, STOP and critical-fault
synchronous safe-off, defensive fault processing, and HAL tick wraparound.
It also verifies safe not-ready behavior when the generated timer handle has no
initialized peripheral instance.

The combined nonzero release/lease-timeout integration case remains unexecuted
and is explicitly classified as host integration or controlled HIL work.

## Clean Firmware Build

Commands:

```text
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Actual result:

```text
[53/53] Linking C executable Industrial_Controller.elf
Memory region         Used Size  Region Size  %age Used
             RAM:        2976 B       128 KB      2.27%
           FLASH:       45896 B       512 KB      8.75%
```

No compiler warnings were observed. Result: PASS.

## Target Identification and Flash

Identification command:

```text
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "init; reset halt; flash probe 0; reset run; shutdown"
```

Actual identification:

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.242736
Info : [stm32f4x.cpu] Cortex-M4 r0p1 processor detected
Info : device id = 0x10006421
Info : flash size = 512 KiB
```

Flash command:

```text
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

Actual flash result:

```text
** Programming Finished **
** Verify Started **
** Verified OK **
** Resetting Target **
```

Result: PASS.

## UART and Internal-Loopback Diagnostic

Connection command:

```text
picocom --baud 115200 /dev/cu.usbmodem1403
```

Startup output after reset:

```text
BOOT: Industrial Controller initialized
PWM: READY channels=4 frequency=20kHz
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_DISPATCHER: READY
RESET_CAUSE: SOFTWARE_RESET
STATE: STANDBY
FAULT: NONE
```

Safe PWM status command `v`:

```text
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=2071 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
PA8: mode=0 af=0 TIM1_clock=0
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

Four individual `n` commands reported selections 1, 2, 3, and 0. Every report
retained requested/applied `[0,0,0,0]`, CCR `[0,0,0,0]`, PA8 mode 0/AF0,
TIM1 clock 0, and `OUTPUT_ENABLE` ODR/software state 0. A following `p` command
reported `STATE: STANDBY`.

Raw loopback output:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=2 ms
```

CAN protocol output:

```text
CAN_PROTOCOL_TEST: STARTED tests=21
CAN_PROTOCOL_TEST: PASS tests=21/21 duration=165 ms
```

Post-test output:

```text
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=3589 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
PA8: mode=0 af=0 TIM1_clock=0
OUTPUT_ENABLE: mode=1 odr=0 software=0
STATE: STANDBY
```

During a later final-image regression sequence, the first protocol-suite start
was correctly rejected with `CAN_PROTOCOL_TEST: PRECONDITION FAILED`. Read-only
status showed `STATE: FAULT`, `FAULT: ANALOG_UNDERVOLTAGE`, and all four PWM
channels plus `OUTPUT_ENABLE` still off. The floating/near-threshold A0 input
then measured 525 mV and returned to `NORMAL`, but the fault remained latched as
designed. No UART fault-clear command was sent. After a standard hardware reset,
the complete safe protocol suite passed 21/21 in 165 ms; post-test analog status
was `NORMAL`, valid, at 521 mV. This event demonstrates that the diagnostic
precondition does not bypass an active fault.

Result: PASS for safe target startup, TIM8/PA8 register inspection, UART
selection behavior, raw internal loopback, and the 21-case CAN protocol suite.
Internal loopback does not validate an external CAN transceiver or physical
CAN bus.

## Logic-Analyzer PWM HIL

Date: 2026-07-17

Fixture and safety boundary:

- logic-analyzer inputs connected to PC6, PC7, PC8, and PC9;
- common logic ground connected;
- no actuator or power load connected;
- UART manual commands selected the four logical PWM channels and requested
  different duty values before RUNNING;
- the unconnected prototype analog input could still trigger its normal
  undervoltage fault and return all PWM outputs to zero.

Actual result:

- the user confirmed that all four pins produced their corresponding PWM
  waveform;
- the supplied Logic 2 capture directly reports one selected waveform at
  75% duty and 20.067 kHz;
- the measured frequency differs from the 20.000 kHz nominal by approximately
  +0.34%, within the resolution shown by this logic-analyzer capture;
- the screenshot does not expose separate numeric measurement tooltips for the
  other three channels, so their exact duty/frequency values are recorded as
  user-confirmed rather than independently extracted measurements.

![Four-channel TIM8 PWM logic-analyzer evidence](evidence/io-pwm-logic-analyzer-2026-07-17.png)

Evidence file:

```text
docs/test-results/evidence/io-pwm-logic-analyzer-2026-07-17.png
SHA-256: 120aa8548bdee2f996794ee23773b2407ff675b86e12fea81173db0d5a2b930a
Image: 2394 x 1612 RGBA PNG
```

Results:

- IO-PWM-T-016: PASS for PC6–PC9 waveform presence and nominal-frequency HIL.
- IO-PWM-T-017: PASS for independent corresponding four-channel duty output.
- Physical STOP/fault/release/timeout shutdown latency remains NOT RUN because
  the supplied capture does not measure those transition edges.

## Remaining Validation

| Test | Status | Follow-up |
|---|---|---|
| CubeMX conflict-check UI capture | NOT RUN | Capture on next user CubeMX generation |
| PB5 register/software state in STANDBY/FAULT | PASS | ODR and software state remained zero; physical-voltage measurement still recommended |
| PC6–PC9 frequency/duty waveforms | PASS | Logic-analyzer-only HIL; one captured measurement is 75% at 20.067 kHz |
| Multi-channel independent waveform | PASS | User confirmed all four corresponding outputs; retain capture as evidence |
| STOP/fault/release/timeout physical latency | HIL REQUIRED | Use controlled nonzero waveform and record latency |
| Future TIM1 bank and BREAK inputs | FUTURE HARDWARE REQUIRED | Review custom PCB circuitry before enabling |
| External output drivers and protection | DESIGN/HIL REQUIRED | Complete before PCB approval |

## Overall Result

All safe executable software, connected-target tests, and logic-analyzer-only
PWM waveform tests for the current-board profile passed. The module is ready
for integration. Physical shutdown-latency measurement, loaded output-driver
validation, and custom-PCB manufacturing approval remain outside this result.
