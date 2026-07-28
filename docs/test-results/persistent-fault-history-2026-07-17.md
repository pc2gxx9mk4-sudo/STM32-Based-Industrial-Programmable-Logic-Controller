# Persistent Fault History Verification — 2026-07-17

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-17 23:29:28 EDT |
| Branch | `feature/persistent-fault-history` |
| Commit at final software test | `01ebc27 test: extend fault journal boundary coverage` |
| Board | NUCLEO-F446RE |
| MCU | STM32F446RET6, OpenOCD device ID `0x10006421` |
| Target voltage | 3.24 V reported by ST-Link |
| Physical F-RAM | Not fitted |
| Toolchain | Arm GNU Toolchain GCC 15.2.1; CMake; Ninja; OpenOCD 0.12.0 |
| Console | USART2/ST-Link VCP, `/dev/cu.usbmodem1403`, 115200 8N1 |

No test entered RUNNING, cleared the real analog fault, set nonzero PWM, or
issued a journal erase. The current board has no F-RAM, so physical journal
claims remain open.

## Static and Architecture Review

`git diff --check` passed. Source inspection confirmed:

- the journal range is exactly `0x1000-0x7FFF`, with 896 32-byte slots;
- every media field is encoded/decoded explicitly and no C struct is written;
- `FaultHistory_RecordEvent()` retains its existing `HAL_GetTick()` and RAM
  work, then performs only one fixed queue notification;
- no `FramDevice`, Storage SPI, delay, retry, or heap call exists in the fault
  transition path;
- a persistence queue failure cannot change the RAM record return result;
- `OutputControl_Process()` and `PwmControl_Process()` run before
  `PersistentFaultHistory_Process()`;
- one journal process call performs at most one media read or write;
- no journal operation occurs in an ISR;
- `StorageSpiBus` remains the only SPI2/CS owner;
- `CanDispatcher` remains the only application CAN receive-FIFO consumer;
- normal UART `j` copies cached state only, while `x` remains RAM-only.

Result: **PASS**.

## Host Tests

Commands:

```bash
cmake -S firmware/Industrial_Controller/tests/host \
  -B /tmp/industrial-controller-host-pfh -G Ninja
cmake --build /tmp/industrial-controller-host-pfh
ctest --test-dir /tmp/industrial-controller-host-pfh --output-on-failure
```

Actual result:

```text
100% tests passed, 0 tests failed out of 20
Total Test time (real) = 0.04 sec
```

Every executable was also run directly to preserve assertion totals. Result:
37,386 assertions, zero failures.

New test results:

```text
PASS fault_history_host_test assertions=80
PASS persistent_fault_history_host_test assertions=32466
```

The new coverage proved:

- unchanged RAM ring chronology, overwrite, clear, timestamps, and queue-fail
  isolation;
- absent media and exactly 112 read-only recovery chunks for an empty journal;
- exact record bytes, explicit fault/event/state mapping, CRC, and commit;
- corruption of every fixed field class, reserved byte, semantic pair, CRC,
  and marker;
- sequence wrap, slot 895-to-zero wrap, boot-session wrap, duplicate sequence,
  half-range conflict, and non-transitive sequence conflict;
- oldest-first pre-initialization RAM backfill;
- 16-entry FIFO capacity and saturating diagnostics;
- one operation per append phase and marker-last ordering;
- terminal progress after each I/O/verification failure;
- an ambiguously committed record never causes a reused sequence;
- every 0-3-byte invalid-marker prefix, 0-27-byte body prefix, and 0-4-byte
  commit prefix under modeled power interruption;
- only a complete four-byte commit is recoverable on the next boot scan.

Result: **PASS**.

## Clean ARM Build

Commands:

```bash
cd firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Actual result:

```text
[67/67] Linking C executable Industrial_Controller.elf
Memory region         Used Size  Region Size  %age Used
RAM                       6720 B       128 KB      5.13%
FLASH                    91404 B       512 KB     17.43%
```

No compiler warning was emitted. Result: **PASS**.

## Target Flash and Boot

Command:

```bash
openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

Actual output:

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.239609
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verified OK **
** Resetting Target **
```

Relevant boot output:

```text
BOOT: Industrial Controller initialized
DIGITAL_INPUTS: READY profile=DEV_PC13 channels=1
DIGITAL_OUTPUTS: READY profile=DEV_PB5 channels=1
ANALOG_INPUTS: READY profile=DEV_PA0 channels=1
PWM: READY channels=4 frequency=20kHz
STORAGE_SPI: READY bus=SPI2 frequency=5.25MHz mode=0 FRAM_CS=PA4 NOR_CS=PC4
FRAM: NOT READY configuration=DISABLED fault_journal=DISABLED diagnostic=e
MODBUS: READY unit=1 profile=38400-8E1 access=READ_ONLY
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_DISPATCHER: READY
RESET_CAUSE: SOFTWARE_RESET
STATE: STANDBY
FAULT: NONE
```

The absent device was rejected by the earlier exact RDID gate, so journal init
performed no scan and no write. Result: **PASS** for absent-media behavior.

## Cached Journal Diagnostic

UART `j` before a fault:

```text
FAULT_JOURNAL: initialized=YES ready=NO conflict=0 phase=IDLE queue=0 records=0 next_slot=0 next_sequence=0 boot_session=0
FAULT_JOURNAL_COUNTERS: scan=0 valid=0 empty=0 format=0 semantic=0 crc=0 recovery_io=0 queued=0 backfill=0 dropped=0 unsupported=0 unavailable=0 appended=0/0 failed=0 append_io=0 verify=0
FAULT_JOURNAL_NEWEST: NONE
```

The Storage diagnostic still showed the single read-only RDID transaction and
zero F-RAM reads/writes:

```text
STORAGE_SPI: ready=YES active=NONE transaction=IDLE begin=1 complete=1 transfers=2 bytes=10 invalid=0 nested=0 hal_fail=0 aborted=0
FRAM: initialized=YES ready=NO id=FF-FF-FF-FF-FF-FF-FF-FF-FF status=0x00 reads=0 writes=0 identity_fail=1 status_fail=0 bounds_fail=0 transport_fail=0 write_enable_fail=0
```

Result: **PASS**.

## Real Fault Isolation and Output Safety

With PA0 unconnected, the existing 100 ms confirmation eventually activated a
real analog-undervoltage fault. No clear command was issued.

Actual UART output:

```text
STATE: FAULT
FAULT: ANALOG_UNDERVOLTAGE
HISTORY: OLDEST_TO_NEWEST
#1 time=21954 ms fault=ANALOG_UNDERVOLTAGE event=ACTIVATED state=FAULT
FAULT_JOURNAL: initialized=YES ready=NO conflict=0 phase=IDLE queue=0 records=0 next_slot=0 next_sequence=0 boot_session=0
FAULT_JOURNAL_COUNTERS: scan=0 valid=0 empty=0 format=0 semantic=0 crc=0 recovery_io=0 queued=0 backfill=0 dropped=0 unsupported=0 unavailable=1 appended=0/0 failed=0 append_io=0 verify=0
FAULT_JOURNAL_NEWEST: NONE
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
DO0: requested=0 applied=0 on=0 off=0 failures=0
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=2884 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
```

The accepted safety event remained present in RAM even though persistence was
unavailable. The journal performed no SPI operation, recorded one unavailable
submission, and did not delay or undo safe outputs. Result: **PASS**.

## Communication Regression

Raw internal loopback:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=1 ms
```

Result: **PASS**.

The full safe protocol suite was attempted only to verify its safety gate:

```text
CAN_PROTOCOL_TEST: PRECONDITION FAILED
STATE: FAULT
FAULT: ANALOG_UNDERVOLTAGE
```

It correctly refused to clear or bypass the real fault. Target protocol-suite
execution is **BLOCKED** until PA0 receives a valid safe stimulus; its host
protocol regression passed in CTest.

Modbus remained read-only and receive-safe with zero transport errors:

```text
MODBUS: app=READY server=READY service=READY state=RECEIVE_ACTIVE direction=RX_SAFE rx_depth=0 tx_length=0 profile=38400-8E1 access=READ_ONLY
```

## Open Hardware Validation

The following remain HIL REQUIRED:

- physical 28 KiB scan timing on the selected fitted F-RAM;
- exact append SPI waveform and reset-time CS behavior at the device;
- controlled power interruption at each physical append phase;
- more-than-896-event physical wrap fixture;
- retention, brownout, slow-ramp, and final-PCB signal/power integrity;
- complete target CAN protocol suite with a valid analog stimulus.

No physical-journal claim is made from host memory or absent-device behavior.

## Integration Branch Verification

The complete feature history was merged with `--no-ff` into
`integration/io-platform`:

```text
bb2716e merge: integrate persistent fault history
```

On the merged tree, `git diff --check` passed, the warning-free clean ARM build
again used 91,404 bytes Flash and 6,720 bytes RAM, and CTest again passed all
20 executables. `main` was not merged or modified.
