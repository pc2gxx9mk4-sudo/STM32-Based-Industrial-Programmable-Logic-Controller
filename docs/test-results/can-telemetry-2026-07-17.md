# CAN Telemetry Verification Record — 2026-07-17

## Record Information

| Item | Value |
|---|---|
| Local time | 2026-07-17 14:17 EDT |
| UTC time | 2026-07-17 18:17 UTC |
| Branch | `feature/can-telemetry` |
| Implementation/test HEAD | `f2ab557` |
| Working-tree note | Documentation result updates remained uncommitted during execution; `AGENTS.md` remained untracked and excluded |
| Board | NUCLEO-F446RE development target |
| MCU evidence | DBGMCU ID `0x10006421` (`0x421` device), 512 KiB factory flash-size word |
| ST-LINK | V2J47M34, serial `0670FF575380535067143052` |
| Target voltage | Approximately 3.24 V |
| UART | `/dev/cu.usbmodem1403`, 115200 baud |
| CAN mode | CAN1 internal loopback, 500 kbit/s |
| Protocol | 1.0 (`0x10`) |
| Toolchain | GNU Arm Embedded GCC 15.2.1, CMake, Ninja, OpenOCD 0.12.0 |

## Scope Under Test

- Periodic status, analog, and diagnostic telemetry
- Best-effort fixed-queue fault events
- Telemetry echo routing through the single-owner dispatcher
- CAN service REC/TEC and error-state snapshots
- `GET_ANALOG` and `GET_DIAGNOSTICS` response layouts
- Query rate limiting and duplicate replay
- Command-response priority and diagnostic pause behavior
- Bus-off control-lease invalidation and immediate mocked safe-off
- Regression of four-channel PWM safety behavior

No external CAN transceiver or physical CANH/CANL test was performed.

## Static Verification

### Commands

```bash
git diff --check

rg -n "CanService_TryReceive\s*\(" \
  firmware/Industrial_Controller/app/src \
  firmware/Industrial_Controller/services/src

rg -n "HAL_Delay|malloc\s*\(|calloc\s*\(|realloc\s*\(|free\s*\(" \
  firmware/Industrial_Controller/app/src/can_telemetry.c \
  firmware/Industrial_Controller/app/src/can_protocol.c \
  firmware/Industrial_Controller/services/src/can_service.c
```

### Actual result

- `git diff --check`: PASS, no output
- Application receive call: only `can_dispatcher.c`
- Service definition: only `can_service.c`
- Blocking delay or dynamic allocation in telemetry paths: no match

Result: **PASS**.

## Clean ARM Build

### Command

```bash
cd firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

### Actual output summary

```text
GNU Arm Embedded GCC 15.2.1
54 build steps completed
RAM:   3416 B / 128 KiB (2.61%)
FLASH: 52900 B / 512 KiB (10.09%)
Compiler warnings observed: none
```

`arm-none-eabi-size` reported:

```text
text=52788 data=100 bss=3316 dec=56204 hex=db8c
```

Result: **PASS**.

## Host Unit and Integration Tests

### Commands

```bash
cmake -S tests/host -B tests/host/build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build tests/host/build
ctest --test-dir tests/host/build --output-on-failure

tests/host/build/pwm_control_host_test
tests/host/build/can_telemetry_host_test
tests/host/build/can_service_host_test
tests/host/build/can_protocol_host_test
```

### Actual CTest output

```text
1/4 pwm_control_host_test ....... Passed
2/4 can_telemetry_host_test ..... Passed
3/4 can_service_host_test ....... Passed
4/4 can_protocol_host_test ...... Passed
100% tests passed, 0 tests failed out of 4
```

### Actual executable summaries

```text
pwm_control_host_test: 317 assertions, 0 failures
can_telemetry_host_test: 129 assertions, 0 failures
can_service_host_test: 52 assertions, 0 failures
can_protocol_host_test: 157 assertions, 0 failures
```

Total: **655 assertions, 0 failures**.

The tests include exact payload bytes, little-endian fields, period gates,
lease-time quantization, rolling-counter wrap, tick wraparound, event order,
queue overflow, bounded retries, malformed echoes, all 14 diagnostic pages,
query rate limits, duplicate replay, CAN error-state transitions, and the
mocked bus-off immediate safe path.

Result: **PASS**.

## Target Identification

### Commands

```bash
ioreg -p IOUSB -l -w 0

openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c init \
  -c "reset halt" \
  -c "mdw 0xE0042000" \
  -c "mdh 0x1FFF7A22" \
  -c "reset run" \
  -c shutdown
```

### Actual output

```text
USB Product Name: STM32 STLink
USB Serial Number: 0670FF575380535067143052
STLINK V2J47M34 (API v2) VID:PID 0483:374B
Target voltage: 3.239609 V
Cortex-M4 r0p1 processor detected
0xe0042000: 10006421
0x1fff7a22: 0200
```

The device ID and 512 KiB flash-size value match the intended STM32F446RE
configuration.

Result: **PASS**.

## Flash and Verify

### Command

```bash
openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

### Actual output

```text
device id = 0x10006421
flash size = 512 KiB
** Programming Finished **
** Verified OK **
** Resetting Target **
```

Result: **PASS**.

## UART and Internal-Loopback Runtime

After the user exited their terminal, the port was verified free and opened with:

```bash
picocom --baud 115200 /dev/cu.usbmodem1403
```

The target was reset through ST-LINK and the following safe UART commands were
executed. No RUN, fault-clear, or nonzero PWM command was issued.

```text
t
t
k
g
p
d
v
t
```

Startup reported:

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

The first idle snapshot showed successful status, analog, and diagnostic
loopback reception with no malformed frame, retry, or CAN error:

```text
CAN_TELEMETRY: ready=YES tx_status=117/0 tx_analog=23/0 tx_diag=11/0 events=0/0/0 queue=0
CAN_TELEMETRY_RX: status=117 analog=23 fault=0 diagnostic=11 malformed=0 retries=0
CAN_HW: ready=YES REC=0 TEC=0 warning=0 passive=0 bus_off=0 observed=0 tx=151 rx=151 busy=0 tx_fail=0 rx_fail=0
CAN_TELEMETRY_LAST_STATUS: id=0x241 data=10 74 01 00 00 00 09 00
CAN_TELEMETRY_LAST_ANALOG: id=0x261 data=10 16 78 02 FD 01 00 03
CAN_TELEMETRY_LAST_DIAGNOSTIC: id=0x2A1 data=10 0A 00 00 00 00 00 03
CAN_TELEMETRY_LAST_FAULT: UNAVAILABLE
```

Two `t` commands were then issued by one automated operation with an exact
2,000 ms wait between them and 250 ms collection windows. Counts changed from
1262/252/125 to 1285/256/127. The observed deltas were therefore 23 status,
4 analog, and 2 diagnostic frames over approximately 2.5 seconds, matching the
100/500/1000 ms schedule without a catch-up burst. Malformed, retry, REC, TEC,
warning, passive, bus-off, transmit-failure, and receive-failure values remained
zero.

The diagnostic results were:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=2 ms
CAN_PROTOCOL_TEST: STARTED tests=25
CAN_PROTOCOL_TEST: PASS tests=25/25 duration=168 ms
STATE: STANDBY
FAULT: NONE
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=2198 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

Result: **PASS** for CAN-TEL-REG-002 through REG-004 and CAN-TEL-TGT-001
through TGT-005.

The unconnected PA0 prototype analog input later remained below its configured
threshold long enough to activate the real `ANALOG_UNDERVOLTAGE` fault. A first
attempt to start `g` in that state correctly returned `PRECONDITION FAILED`.
The fault was not cleared. The board was reset as authorized by the user, and
the safe suite was started only after the system again reported STANDBY with no
active fault; the suite does not enter RUNNING, clear faults, or command nonzero
PWM. Telemetry subsequently published the later activated fault event. This is
expected with the current unconditioned prototype input and is not evidence of
an external CAN fault.

The complete selected UART evidence is retained in
`docs/test-results/evidence/can-telemetry-uart-2026-07-17.txt`.

## Overall Result

| Layer | Result |
|---|---|
| Requirements/design/protocol consistency | PASS |
| Static checks | PASS |
| Clean ARM build | PASS |
| Host unit/integration tests | PASS — 655 assertions |
| Target identification | PASS |
| Flash and verify | PASS |
| UART startup and telemetry observation | PASS |
| Raw CAN internal loopback regression | PASS — 2 ms |
| Safe 25-case protocol diagnostic | PASS — 25/25, 168 ms |
| External CAN physical layer | HARDWARE REQUIRED |

The module is complete for host and target internal-loopback scope. No claim is
made that internal loopback validates CANH/CANL, a transceiver, termination,
arbitration with another node, error injection, EMC, or production safety.

## Follow-Up

1. Re-run `git diff --check` after documentation updates.
2. Commit the result record separately.
3. Merge only into an integration branch; do not merge to `main` without
   explicit user approval.
