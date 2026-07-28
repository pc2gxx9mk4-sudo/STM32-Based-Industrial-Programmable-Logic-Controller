# SPI NOR Device Verification — 2026-07-18

## Result

Software and current-board absent-NOR behavior: **PASS**

Physical `W25Q128JVSIQ` program, erase, power-interruption, and shared-bus
validation: **NOT RUN — HIL REQUIRED**

Complete CAN protocol target regression: **BLOCKED BY ACTIVE SAFETY FAULT**

## Test Context

- Date/time: 2026-07-18 00:31 EDT
- Branch: `feature/spi-nor-device`
- Tested implementation/test commit: `4d15433`
- Working-tree state: test-plan and result documentation pending; untracked
  `AGENTS.md` excluded
- Board: ST NUCLEO-F446RE
- MCU: STM32F446, chip ID `0x421`, 512 KiB Flash, 128 KiB SRAM
- ST-Link: V2J47S34 / V2J47M34 API report, VID:PID `0483:374B`
- ST-Link serial: `0670FF575380535067143052`
- Target voltage during flash: approximately 3.24 V
- UART: USART2 ST-Link VCP `/dev/cu.usbmodem1403`, 115200 8N1
- External NOR: not fitted
- External F-RAM: not fitted
- CAN: CAN1 internal loopback, 500 kbit/s
- Arm GCC: 15.2.1 (`Arm GNU Toolchain 15.2.Rel1`)
- Host compiler: AppleClang 17.0.0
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
./build-host/nor_flash_device_host_test
./build-host/storage_spi_bus_host_test
./build-host/persistent_storage_scheduler_host_test
```

### Target identification, flash, and UART

```bash
st-info --probe

openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"

picocom --baud 115200 /dev/cu.usbmodem1403
```

Read-only UART commands used: `e`, `k`, `g`, `p`, `d`, and `v`.

## Build Evidence

`git diff --check` passed. The clean ARM build completed without compiler or
linker errors:

```text
Memory region         Used Size  Region Size  %age Used
RAM                       8800 B       128 KB      6.71%
FLASH                   102204 B       512 KB     19.49%
```

ELF section totals and digest:

```text
text=102092 data=100 bss=8696 dec=110888
SHA-256=bd02c536c38f17ff0fc4e9f559cd3a675c46cb5a627b8d4b1726805d51a87319
```

OpenOCD identified the Cortex-M4 STM32F446 target, programmed the 512 KiB
device, completed verify, and reported `** Verified OK **` before reset.

## Host Test Evidence

All 23 registered host executables passed:

```text
100% tests passed, 0 tests failed out of 23
```

New or modified focused executables reported:

```text
SPI NOR host tests: PASS assertions=6176
PASS storage_spi_bus_host_test assertions=439
Persistent storage scheduler host tests: PASS assertions=21
```

Coverage includes the exact JEDEC/status gate, floating and alternate
identities, unsafe status bits, first/last address bounds, page crossing,
caller-buffer copying, 0-to-1 precheck, WREN/WEL sequencing, every program
transport phase, program corruption, aligned first/last sector validation,
complete 4 KiB erase verification, erase corruption, 1 ms poll limiting,
10 ms/1000 ms timeouts across tick wrap, fixed counter saturation, absence of
chip-erase/status-write opcodes, bus cleanup, and scheduler priority.

## Target Identity and Flash Evidence

The read-only ST-Link probe found exactly one target:

```text
Found 1 stlink programmers
version:    V2J47S34
serial:     0670FF575380535067143052
flash:      524288 (pagesize: 131072)
sram:       131072
chipid:     0x421
dev-type:   STM32F446
```

OpenOCD additionally reported VID:PID `0483:374B`, Cortex-M4 r0p1, and target
voltage 3.236-3.243 V. This uniquely matched the intended NUCLEO-F446RE.

## Target UART Evidence

Controlled reset startup:

```text
BOOT: Industrial Controller initialized
DIGITAL_INPUTS: READY profile=DEV_PC13 channels=1
DIGITAL_OUTPUTS: READY profile=DEV_PB5 channels=1
ANALOG_INPUTS: READY profile=DEV_PA0 channels=1
PWM: READY channels=4 frequency=20kHz
STORAGE_SPI: READY bus=SPI2 frequency=5.25MHz mode=0 FRAM_CS=PA4 NOR_CS=PC4
SPI_NOR: NOT READY staged_storage=DISABLED program_commands=0 erase_commands=0 diagnostic=e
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

The cached external-storage diagnostic proved an absent device was rejected
after a single read-only identity transaction. It recorded no modifying
request or command:

```text
STORAGE_SPI: ready=YES active=NONE transaction=IDLE begin=2 complete=2 transfers=4 bytes=14 invalid=0 nested=0 hal_fail=0 aborted=0
SPI_NOR: initialized=YES ready=NO id=FF-FF-FF status1=0x00 status2=0x00 operation=NONE phase=IDLE result=NONE address=0x000000 length=0 requests=0/0 commands=0/0/0 success=0/0 timeout=0 verify_fail=0 transport_fail=0
FRAM: initialized=YES ready=NO id=FF-FF-FF-FF-FF-FF-FF-FF-FF status=0x00 reads=0 writes=0 identity_fail=1 status_fail=0 bounds_fail=0 transport_fail=0 write_enable_fail=0
```

Raw CAN internal loopback passed:

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=2 ms
```

The unpowered/unconnected PA0 prototype input later triggered the real analog
interlock. The complete safe CAN protocol suite correctly refused to start;
the test did not clear the fault or bypass STANDBY requirements:

```text
CAN_PROTOCOL_TEST: PRECONDITION FAILED
STATE: FAULT
FAULT: ANALOG_UNDERVOLTAGE
```

Safe-output inspection remained explicit:

```text
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=2237 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

The raw loopback result proves only the internal MCU path. The protocol-suite
block is recorded as a safety-gated target limitation, not as PASS and not as a
NOR driver failure.

## Test Matrix Disposition

- NOR-T001 through NOR-T018: PASS by host fault-injection tests.
- NOR-T019: PASS by source review, `git diff --check`, and clean ARM build.
- NOR-T020: PASS on the current NUCLEO with NOR absent and zero write commands.
- NOR-T021: BLOCKED after raw loopback PASS because the real analog fault
  correctly prevented the safe protocol suite from starting.
- NOR-T022 through NOR-T024: NOT RUN — selected physical NOR and controlled HIL
  are required.

## Remaining Validation

On a fixture or custom PCB fitted with the approved `W25Q128JVSIQ`, reserve a
dedicated scratch sector and validate JEDEC/status, page program, 4 KiB erase,
timing, readback, shared F-RAM/NOR chip-select isolation, controlled
power-interruption behavior, voltage/temperature margins, and routed-board
signal integrity. Do not use a future staged image or recovery bank as scratch.

This evidence does not validate a bootloader, signed image, external CAN bus,
physical F-RAM, EMC, environmental limits, or functional-safety certification.

## Integration Merge Verification

- Feature tip: `582dc84`
- No-fast-forward integration merge: `82b504e`
- Integration branch: `integration/io-platform`
- Post-merge `git diff --check`: PASS
- Post-merge clean Arm GCC build: PASS, 102,204 B Flash and 8,800 B RAM
- Post-merge host regression: PASS, 23/23 executables
- `main`: unchanged at `1b5656f`
- `AGENTS.md`: remained untracked and was not committed
