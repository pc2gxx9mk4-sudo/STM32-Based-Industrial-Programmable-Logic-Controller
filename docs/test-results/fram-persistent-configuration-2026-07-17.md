# F-RAM Persistent Configuration Verification — 2026-07-17

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-17 22:56:57 EDT |
| Branch | `feature/fram-persistent-configuration` |
| Base commit at execution | `1821374 feat: add F-RAM configuration core` plus scoped working-tree integration |
| Board | NUCLEO-F446RE |
| MCU | STM32F446RET6, OpenOCD device ID `0x10006421` |
| Target voltage | 3.24 V reported by ST-Link |
| Physical F-RAM | Not fitted |
| Toolchain | Arm GNU Toolchain GCC 15.2.1; CMake; Ninja; OpenOCD 0.12.0 |
| Console | USART2/ST-Link VCP, `/dev/cu.usbmodem1403`, 115200 8N1 |

The current board has no F-RAM or analog frontend attached. Target storage
initialization was therefore limited to the normal read-only identity probe.
No test entered RUNNING, cleared a real fault, or requested nonzero output.

## CubeMX and Static Review

The generated profile was inspected before application integration:

- SPI2 full-duplex master on PB13/PB14/PB15, AF5;
- 8-bit, MSB first, mode 0, software NSS, prescaler 8 (5.25 Mbit/s);
- no SPI IRQ or DMA;
- PA4 `FRAM_CS` and PC4 `NOR_CS` output High before output-mode setup;
- no conflict with TIM8 PC6-PC9, CAN PB8/PB9, USART2 PA2/PA3, USART3
  PC10/PC11/PC12, ADC PA0, or SWD;
- generated SPI HAL sources are included by CMake;
- `CanDispatcher` remains the only application caller of
  `CanService_TryReceive()`;
- no heap, `HAL_Delay()`, retry loop, or ISR storage access exists;
- only `StorageSpiBus` calls SPI2 HAL transfer APIs or owns both storage CS;
- persistent records are serialized field-by-field rather than by writing C
  structures.

The `.ioc` contains the complete SPI2 peripheral and pin records, and the
generated `main.c` calls `MX_SPI2_Init()`. CubeMX nevertheless omitted SPI2
from its `ProjectManager.functionlistsort` ordering metadata, as it had
previously done for other peripherals. This metadata inconsistency did not
remove the generated declaration, source, startup call, or build dependency;
it remains a required post-regeneration review item and was not hand-edited.

CubeMX regeneration reinserted a direct `MX_IWDG_Init()` call. It was removed
after review because `WatchdogManager_Init()` intentionally owns delayed
watchdog startup. The generated GPIO/SPI configuration itself was not manually
changed.

`git diff --check` initially found one CubeMX-created blank line at the end of
`tim.h`; after removing only that whitespace, the check passed.

## Host Build and Tests

Commands:

```bash
cmake -S firmware/Industrial_Controller/tests/host \
  -B /tmp/industrial-controller-host-fram -G Ninja
cmake --build /tmp/industrial-controller-host-fram
ctest --test-dir /tmp/industrial-controller-host-fram --output-on-failure
```

Actual result:

```text
100% tests passed, 0 tests failed out of 18
Total Test time (real) = 0.04 sec
```

All test binaries were then executed directly so their assertion totals were
preserved. Result: 4,840 assertions, zero failures.

New module results:

```text
PASS fram_device_host_test assertions=922
PASS persistent_configuration_host_test assertions=373
PASS storage_spi_bus_host_test assertions=408
```

The tests covered exact RDID/status gating, opcode and address bytes, bounds,
WREN/WEL/WRDI cleanup, every relevant transport failure, CRC known vector,
explicit little-endian record fields, alternating slots, duplicate-store
suppression, corruption, torn writes, verify-before-commit, schema and
generation conflicts, wraparound, output-buffer preservation, nested bus
requests, both-CS cleanup, and saturating counters.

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
[66/66] Linking C executable Industrial_Controller.elf
Memory region         Used Size  Region Size  %age Used
RAM                       5960 B       128 KB      4.55%
FLASH                    85340 B       512 KB     16.28%
```

No compiler warning was emitted. Result: **PASS**.

## Target Identification, Flash, and Boot

Flash command:

```bash
openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

Actual identification and flash output:

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.242736
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verified OK **
** Resetting Target **
```

Relevant UART boot output:

```text
BOOT: Industrial Controller initialized
DIGITAL_INPUTS: READY profile=DEV_PC13 channels=1
DIGITAL_OUTPUTS: READY profile=DEV_PB5 channels=1
ANALOG_INPUTS: READY profile=DEV_PA0 channels=1
PWM: READY channels=4 frequency=20kHz
STORAGE_SPI: READY bus=SPI2 frequency=5.25MHz mode=0 FRAM_CS=PA4 NOR_CS=PC4
FRAM: NOT READY configuration=DISABLED diagnostic=e
MODBUS: READY unit=1 profile=38400-8E1 access=READ_ONLY
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_DISPATCHER: READY
RESET_CAUSE: SOFTWARE_RESET
STATE: STANDBY
FAULT: NONE
```

Result: **PASS**. The missing F-RAM is an expected not-ready condition, not
evidence that physical storage works.

## Read-Only Storage Diagnostic

Stimulus: UART command `e`.

Actual output:

```text
STORAGE_SPI: ready=YES active=NONE transaction=IDLE begin=1 complete=1 transfers=2 bytes=10 invalid=0 nested=0 hal_fail=0 aborted=0
FRAM: initialized=YES ready=NO id=FF-FF-FF-FF-FF-FF-FF-FF-FF status=0x00 reads=0 writes=0 identity_fail=1 status_fail=0 bounds_fail=0 transport_fail=0 write_enable_fail=0
PERSISTENT_CONFIG: ready=NO slot_a=INVALID slot_b=INVALID active=NONE generation=0 schema=0 length=0 loads=0/0 stores=0/0 recovery=0 format_fail=0 crc_fail=0 io_fail=0 verify_fail=0
```

The exact identity gate rejected the absent device. The transaction was
complete and idle, both CS were released by the service, and no write was
recorded. Result: **PASS**.

## Regression and Safety Results

Raw CAN internal loopback:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=1 ms
```

Result: **PASS**.

The safe CAN protocol suite was attempted with UART command `g`:

```text
CAN_PROTOCOL_TEST: PRECONDITION FAILED
STATE: FAULT
FAULT: ANALOG_UNDERVOLTAGE
```

The unconnected PA0 crossed the existing 100 ms analog-undervoltage
confirmation threshold. The diagnostic correctly refused to run instead of
clearing the real fault or bypassing its STANDBY requirement. Full on-target
protocol regression is **BLOCKED** until PA0 receives a valid safe stimulus.
Host CAN protocol regression still passed as part of CTest.

Read-only output and communication snapshots after the fault were:

```text
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=42 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
DO0: requested=0 applied=0 on=0 off=0 failures=0
MODBUS: app=READY server=READY service=READY state=RECEIVE_ACTIVE direction=RX_SAFE rx_depth=0 tx_length=0 profile=38400-8E1 access=READ_ONLY
```

Result: **PASS for fail-safe behavior**. The legitimate fault remained active,
all requested/applied outputs remained zero, and Modbus remained receive-safe.

## Open Hardware Validation

The following items were not run and remain HIL REQUIRED:

- exact CY15B256Q RDID/status on a fitted device;
- physical read/write and WREN/WEL/WRDI waveforms;
- reset-time CS levels measured at the device;
- power interruption during each commit phase;
- retention, brownout, slow-ramp, and final-PCB signal/power integrity;
- full target CAN protocol suite with a valid analog stimulus.

No physical-storage claim is made from the host model or absent-device boot.

## Integration Branch Verification

The complete feature history was merged with `--no-ff` into
`integration/io-platform`:

```text
9e7ebcf merge: integrate F-RAM persistent configuration
```

On the merged tree, `git diff --check` passed, the clean ARM build again used
85,340 bytes Flash and 5,960 bytes RAM without warnings, and CTest again passed
18/18 executables. `main` was not merged or modified.
