# External CAN Interface Verification — 2026-07-17

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-17 15:48:35 EDT |
| Branch | `feature/external-can-interface` |
| Firmware commit under test | `475b623` plus documentation-only working-tree updates |
| Board | NUCLEO-F446RE |
| MCU evidence | DBGMCU IDCODE `0x10006421`, 512 KiB Flash |
| ST-LINK | V2J47M34, serial `0670FF575380535067143052` |
| Target voltage | 3.23–3.24 V reported by OpenOCD |
| UART | `/dev/cu.usbmodem1403`, 115200 bit/s |
| CAN hardware | MCU-internal loopback only; no transceiver or second node available |
| ARM compiler | Arm GNU Toolchain 15.2.Rel1, GCC 15.2.1 |
| CMake / Ninja | CMake 4.4.0 / Ninja 1.13.2 |
| OpenOCD | 0.12.0 |

`AGENTS.md` remained untracked and was not staged. `build-host/` was a generated
untracked test directory and was not part of the firmware under test.

## Static and Build Verification

Commands:

```bash
git diff --check

rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
arm-none-eabi-size build/Industrial_Controller.elf
```

Result: PASS. The clean build completed all 54 steps without a compiler warning.

```text
Memory region         Used Size  Region Size  %age Used
RAM                       3456 B       128 KB      2.64%
FLASH                    54336 B       512 KB     10.36%

text    data    bss    dec    hex
54224   100     3356   57680  e150
```

Source searches confirmed:

- CanDispatcher remains the only application caller of
  `CanService_TryReceive()`.
- CanService contains no heap allocation, `HAL_Delay()`, or blocking recovery
  wait.
- PB8/PB9 AF9 is unique in the audited STM32F446RE LQFP64 allocation.
- Raw and protocol self-loopback diagnostics reject a non-loopback service mode.

## Host Tests

Commands:

```bash
cmake -S firmware/Industrial_Controller/tests/host \
  -B firmware/Industrial_Controller/build-host -G Ninja
cmake --build firmware/Industrial_Controller/build-host
ctest --test-dir firmware/Industrial_Controller/build-host \
  --output-on-failure -V
```

Result: PASS, 4/4 executables and 757/757 assertions.

```text
pwm_control_host_test:   317 assertions, 0 failures
can_telemetry_host_test: 129 assertions, 0 failures
can_service_host_test:   148 assertions, 0 failures
can_protocol_host_test:  163 assertions, 0 failures
```

The CAN service suite verified loopback and normal modes, generated-policy
rejection, exact normal request filtering, HAL failure behavior, bus-off traffic
suppression, 1000 ms stable recovery, recovery interruption, tick wraparound,
saturating counters, and diagnostic strings. The protocol suite verified that
bus-off safe-off and STANDBY enforcement is unconditional even if no active
lease remains.

## Flash Verification

Command:

```bash
openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

Result: PASS.

```text
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verified OK **
** Resetting Target **
```

## UART and Internal-Loopback Verification

Connection:

```bash
picocom --baud 115200 /dev/cu.usbmodem1403
```

Startup result: PASS.

```text
BOOT: Industrial Controller initialized
PWM: READY channels=4 frequency=20kHz
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_DISPATCHER: READY
STATE: STANDBY
FAULT: NONE
```

Raw loopback command `k`: PASS.

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=2 ms
```

Safe protocol command `g`: PASS.

```text
CAN_PROTOCOL_TEST: STARTED tests=25
CAN_PROTOCOL_TEST: PASS tests=25/25 duration=168 ms
```

Post-test state and outputs: PASS.

```text
STATE: STANDBY
FAULT: NONE
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=2188 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
PA8: mode=0 af=0 TIM1_clock=0
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

CAN service snapshot: PASS.

```text
CAN_HW: initialized=YES ready=YES mode=LOOPBACK recovery=OPERATIONAL REC=0 TEC=0 warning=0 passive=0 bus_off=0 observed=0
CAN_HW_COUNTERS: tx=664 rx=664 busy=0 tx_fail=0 rx_fail=0 bus_off=0 recovered=0 interrupted=0 suppressed_tx=0 suppressed_rx=0
```

## Observed Precondition Rejection

An earlier `g` attempt returned `PRECONDITION FAILED` after the unconnected
analog input had enough time to raise a real analog fault. Read-only GDB
inspection found `SYSTEM_STATE_FAULT`, zero PWM request/application values, and
no active control lease. The diagnostic correctly refused to clear or bypass
the fault. No code or safety precondition was weakened.

The board was reset using the previously authorized recovery procedure. The
same non-driving suite then completed in 168 ms before the absent stable analog
source could assert the fault again. This observation does not validate the
future analog front end; it confirms that the diagnostic interlock works.

## External CAN Status

All external physical-layer tests remain HIL REQUIRED. No claim is made for
ISO1042 operation, isolated-power behavior, CANH/CANL levels, termination,
external ACK/arbitration, bus-off generation, EMC, or two-node communication.
Those tests require the reviewed transceiver hardware and a second CAN node.
