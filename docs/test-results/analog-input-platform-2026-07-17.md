# Industrial Analog Input Platform Test Result — 2026-07-17

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-17 19:22 EDT |
| Branch | `feature/analog-input-platform` |
| Tested source | `65728f4` implementation plus `de28b5d` tests |
| Documentation baseline | `b4cff6a` |
| Board | NUCLEO-F446RE |
| MCU | STM32F446RET6, device ID `0x10006421` |
| Debug probe | ST-Link V2J47M34, serial `0670FF575380535067143052` |
| Target voltage | approximately 3.24 V |
| UART | `/dev/cu.usbmodem1403`, 115200 baud |
| Toolchain | Arm GNU GCC 15.2.1, CMake, Ninja |
| CAN mode | CAN1 internal loopback, 500 kbit/s |

The executable image was built from the same firmware content represented by
the two tested commits. Only this result record and status documents changed
after the executable tests.

## Commands

```bash
cmake --build build-host-analog
ctest --test-dir build-host-analog -V

rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build

openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "init; reset halt; flash probe 0; flash info 0; shutdown"

openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"

picocom --baud 115200 /dev/cu.usbmodem1403
```

UART commands used were `a`, `p`, `d`, `o`, `v`, and `k`; the target was then
reset before `g`. No command entered RUNNING, cleared a fault, or requested a
nonzero output.

## Host Test Result

Result: **PASS**

All 11 host executables passed with warnings treated as errors. The complete
run executed 2,455 assertions with zero failures.

| Executable | Assertions | Result |
|---|---:|---|
| `pwm_control_host_test` | 324 | PASS |
| `digital_input_bank_host_test` | 183 | PASS |
| `safety_input_host_test` | 67 | PASS |
| `analog_input_bank_host_test` | 721 | PASS |
| `analog_monitor_host_test` | 368 | PASS |
| `digital_output_bank_host_test` | 256 | PASS |
| `output_control_host_test` | 62 | PASS |
| `fault_manager_output_host_test` | 30 | PASS |
| `can_telemetry_host_test` | 129 | PASS |
| `can_service_host_test` | 148 | PASS |
| `can_protocol_host_test` | 167 | PASS |

The new coverage includes configuration rejection, independent two-channel
filtering, integer scaling and saturation, exact thresholds, abnormal-candidate
changes, stale detection/recovery, tick wraparound, counter saturation, PA0
acquisition scheduling, ISR boundaries, analog fault policy, fault-clear
conditions, and unchanged CAN channel-zero encoding.

## Clean ARM Build Result

Result: **PASS**

```text
[57/57] Linking C executable Industrial_Controller.elf
Memory region         Used Size  Region Size  %age Used
             RAM:        3928 B       128 KB      3.00%
           FLASH:       63296 B       512 KB     12.07%
```

No compiler warning was observed. `git diff --check` passed. Static inspection
confirmed that the bank has no HAL, fault, UART, or CAN dependency; there is no
heap, runtime delay, or busy wait; `.ioc`, `adc.c`, and `gpio.c` were unchanged;
and `CanDispatcher` remains the only production caller of
`CanService_TryReceive()`.

## Flash and Target Result

Target identification and flash/verify: **PASS**

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.242736
Info : [stm32f4x.cpu] Cortex-M4 r0p1 processor detected
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verified OK **
** Resetting Target **
```

Startup evidence:

```text
BOOT: Industrial Controller initialized
DIGITAL_INPUTS: READY profile=DEV_PC13 channels=1
DIGITAL_OUTPUTS: READY profile=DEV_PB5 channels=1
ANALOG_INPUTS: READY profile=DEV_PA0 channels=1
PWM: READY channels=4 frequency=20kHz
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_DISPATCHER: READY
RESET_CAUSE: SOFTWARE_RESET
STATE: STANDBY
FAULT: NONE
```

Read-only PA0 result:

```text
ANALOG: raw=635 filtered=700 voltage=564 mV status=NORMAL valid=YES
ANALOG_DIAGNOSTICS: ready=1 ever_valid=1 accepted=1032 rejected=0 stale=0 recoveries=0 start_failures=0 adc_errors=0 overruns=0
```

This proves acquisition continuity and coherent software diagnostics for the
existing PA0 development input. It is not calibrated voltage-accuracy evidence.

CAN regression:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=1 ms
CAN_PROTOCOL_TEST: STARTED tests=25
CAN_PROTOCOL_TEST: PASS tests=25/25 duration=168 ms
```

Post-diagnostic safe state:

```text
STATE: STANDBY
FAULT: NONE
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DO0: requested=0 applied=0 on=0 off=0 failures=0
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

## Remaining Hardware Validation

The following remain **HIL REQUIRED** or **HARDWARE REQUIRED**:

- user-generated PA0/PA1 two-rank ADC1 scan/DMA profile;
- protected 0–10 V and 4–20 mA front ends;
- calibrated voltage/current sweep, tolerance, noise and temperature error;
- current-loop open/short behavior and voltage-input wiring diagnostics;
- unpowered injection, parasitic-power, grounding and isolation review;
- protection, ESD/EFT/surge and EMC validation.

No conclusion from internal loopback is extended to an external CAN physical
bus.

## Overall Result

**PASS for the frozen software/current-PA0 scope.** Future channel-one
acquisition and industrial electrical behavior remain explicitly outside this
result.

## Integration Regression

The feature was merged with `--no-ff` into `integration/io-platform` at
`f1ae235`. On the merged tree, all 11 host executables passed again and a second
clean ARM build completed with the same 3,928-byte RAM and 63,296-byte Flash
usage. No merge conflict occurred. `main` was not modified.
