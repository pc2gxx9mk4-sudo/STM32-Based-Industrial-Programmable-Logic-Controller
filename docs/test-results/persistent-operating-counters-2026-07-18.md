# Persistent Operating Counters Verification — 2026-07-18

## Result

Software and current-board absent-F-RAM behavior: **PASS**

Populated F-RAM power-interruption and timing validation: **NOT RUN — HIL
REQUIRED**

External CAN electrical validation: **NOT IN SCOPE — internal loopback only**

## Test Context

- Date/time: 2026-07-18 00:04 EDT
- Branch: `feature/persistent-operating-counters`
- Tested implementation commit: `2395abc`
- Working-tree state during final recording: implementation committed; test
  plan and this result record pending commit; untracked `AGENTS.md` excluded
- Board: ST NUCLEO-F446RE
- MCU: STM32F446RE, DBGMCU ID `0x10006421`, 512 KiB flash
- ST-Link: V2J47M34, USB VID:PID `0483:374B`
- ST-Link serial: `0670FF575380535067143052`
- Target voltage during probe/flash: approximately 3.24 V
- UART: USART2 ST-Link VCP `/dev/cu.usbmodem1403`, 115200 8N1
- External F-RAM: not fitted
- CAN: CAN1 internal loopback, 500 kbit/s
- Arm GCC: 15.2.1 (`Arm GNU Toolchain 15.2.Rel1`)
- CMake: 4.4.0
- Ninja: 1.13.2
- OpenOCD: 0.12.0

## Commands

### Clean firmware build

```bash
cd firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

### Clean host build and regression

```bash
cd firmware/Industrial_Controller
rm -rf build-host
cmake -S tests/host -B build-host -G Ninja
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

### Target identification and flash

```bash
openocd \
  -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "init; halt; mdw 0xE0042000 1; flash info 0; resume; shutdown"

openocd \
  -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

### UART test

```bash
picocom --baud 115200 /dev/cu.usbmodem1403
```

Read-only commands used: `q`, `e`, `p`, `v`, `o`, `k`, and `g`.

## Build Evidence

Clean firmware build completed without compiler or linker errors.

```text
Memory region         Used Size  Region Size  %age Used
RAM                       8168 B       128 KB      6.23%
FLASH                    97844 B       512 KB     18.66%
```

ELF section totals:

```text
text=97732 data=100 bss=8064 dec=105896
SHA-256=9ef6e66ea521c5130e2a6266cc0f4e66781823c422f5888b9e67a7d15a1380ef
```

OpenOCD completed programming and reported `** Verified OK **`.

## Host Test Evidence

The clean host suite passed all 22 registered tests:

```text
100% tests passed, 0 tests failed out of 22
```

New focused executables reported:

```text
Persistent operating counter host tests: PASS assertions=943
Persistent storage scheduler host tests: PASS assertions=13
```

Coverage includes all six reset causes, exact F-RAM address bounds, blank and
mixed-generation recovery, corrupt CRC and missing commit fallback, equal and
ambiguous generation conflicts, non-transitive serial conflict, RUN entry and
exit time, 10 s checkpoint request, tick wraparound, interrupted RUN recovery,
32-bit/64-bit saturation, commit-last ordering, coalesced follow-up snapshots,
retry backoff and disable threshold, generation wrap, absent media, scan I/O
failure, cached diagnostics, and fault-journal scheduling priority.

## Target UART Evidence

Startup after a controlled ST-Link reset:

```text
BOOT: Industrial Controller initialized
PWM: READY channels=4 frequency=20kHz
STORAGE_SPI: READY bus=SPI2 frequency=5.25MHz mode=0 FRAM_CS=PA4 NOR_CS=PC4
FRAM: NOT READY configuration=DISABLED fault_journal=DISABLED operating_counters=RAM_ONLY diagnostic=e
MODBUS: READY unit=1 profile=38400-8E1 access=READ_ONLY
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_DISPATCHER: READY
RESET_CAUSE: SOFTWARE_RESET
STATE: STANDBY
FAULT: NONE
```

Read-only persistent counter diagnostic:

```text
OPERATING_COUNTERS: initialized=YES ready=NO conflict=0 disabled=1 phase=IDLE pending=1 active=0 retry=0 records=0 newest_slot=255 generation=0 next_slot=0 next_generation=1
OPERATING_COUNTER_VALUES: boots=1 last_reset=SOFTWARE_RESET run_ms=0 run_entries=0 run_exits=0 interrupted=0 running=0 committed_running=0 resets_unknown=0 resets_power=0 resets_pin=0 resets_software=1 resets_iwdg=0 resets_multiple=0
OPERATING_COUNTER_DIAGNOSTICS: scan=0 valid=0 empty=0 format=0 crc=0 recovery_io=0 requests=1 coalesced=0 writes=0/0 failed=0 write_io=0 verify=0 retries=0 consecutive=0
```

The absent F-RAM was rejected by exact identity checking. No F-RAM data access
or write occurred:

```text
FRAM: initialized=YES ready=NO ... reads=0 writes=0 identity_fail=1 ...
```

The board later entered FAULT because the prototype analog input has no valid
external measurement source. Safe output diagnostics remained explicit:

```text
STATE: FAULT
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=1477 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
DO0: requested=0 applied=0 on=0 off=0 failures=0
```

Safe CAN diagnostic results:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=1 ms
CAN_PROTOCOL_TEST: PRECONDITION FAILED
```

The raw result proves only the MCU internal loopback path. The protocol suite
correctly refused to run after the real analog fault; no fault was cleared and
the system was not placed in RUNNING.

## Failure Found and Corrected

The first target run exposed that newlib-nano did not render `%llu`; UART
printed `run_ms=lu` and subsequent variadic fields were misaligned. The data
model and host tests were unaffected. Commit `2395abc` replaced long-long
`printf` formatting with a bounded 21-byte unsigned 64-bit decimal converter.
The target was reflashed and the exact corrected output above was observed.

## Test Matrix Disposition

- POC-T001 through POC-T017: PASS by host tests.
- POC-T018: PASS on the current NUCLEO with F-RAM absent.
- POC-T019: PASS by final clean Arm GCC and host builds.
- POC-T020: PASS, 22/22 host regression tests.
- POC-T021: NOT RUN — populated F-RAM and controlled power-cut HIL required.
- POC-T022: NOT RUN — populated F-RAM and controlled RUN/reset HIL required.
- POC-T023: NOT RUN — populated F-RAM raw-media inspection required.

## Follow-Up

Populate the approved `CY15B256Q-SXE` circuit on a controlled prototype before
executing destructive power-cut and raw-media tests. Keep all loads
disconnected, use the maintenance interlock, and capture power, F-RAM chip
select, SPI clock/data, and reset timing. Current evidence must not be used to
claim external F-RAM, external CAN, EMC, or industrial safety certification.

## Integration Merge Verification

- Feature tip: `e8be788`
- No-fast-forward integration merge: `13f5e1f`
- Integration branch: `integration/io-platform`
- Post-merge Arm GCC build: PASS, same 97,844 B Flash and 8,168 B RAM
- Post-merge `git diff --check`: PASS
- `main`: unchanged at `1b5656f`
- `AGENTS.md`: remained untracked and was not committed
