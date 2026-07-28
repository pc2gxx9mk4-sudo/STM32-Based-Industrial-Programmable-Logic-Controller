# Firmware Update Coordinator Verification — 2026-07-18

## Test Context

| Item | Value |
|---|---|
| Date | 2026-07-18 EDT |
| Branch | `feature/firmware-update-transport` |
| Implementation/test tip | `1fcb0d3` plus result-document updates |
| Board | NUCLEO-F446RE, ST-Link serial `0670FF575380535067143052` |
| MCU | STM32F446RET6, device ID `0x10006421`, 512 KiB Flash |
| Target voltage | 3.239609 V during program/verify |
| Toolchain | Arm GNU 15.2.Rel1, CMake 4.4.0, Ninja 1.13.2, OpenOCD 0.12.0 |
| External NOR / service input | Not fitted / not configured |

## Commands

```bash
git diff --check

cd firmware/Industrial_Controller
rm -rf build build-host
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
cmake -S tests/host -B build-host -G Ninja
cmake --build build-host
ctest --test-dir build-host --output-on-failure

openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
picocom --baud 115200 /dev/cu.usbmodem1403
```

## Build and Host Results

- `git diff --check`: PASS.
- Warning-free clean ARM build: PASS.
- Linker budget: 110,316 bytes Flash (21.04%) and 9,952 bytes RAM (7.59%).
- Section totals: 110,204 bytes text, 100 bytes data, 9,848 bytes BSS.
- ELF SHA-256:
  `554b6a4b7f4acbd8aa92cd529822d87d3a2574763e9e2abf4e8625ca708ad7ce`.
- Full host regression: PASS, 25 of 25 executables.
- Focused coordinator test: PASS, 2,343 assertions.
- Source audit: `CanDispatcher` remains the sole application caller of
  `CanService_TryReceive()`; the coordinator has no heap, delay, ISR, CAN FIFO,
  NOR, or SPI ownership.

Host coverage includes invalid configuration, read-only snapshots,
authorization denial/loss, all open preconditions, exclusive owner/token
validation, token wrap with zero skipped, keepalive, accepted/rejected writes,
copied chunks, progress, synchronous/asynchronous failures, explicit abort,
timeout across tick wrap, finalization's one-way boundary, terminal recovery,
counter saturation, and stable diagnostic strings.

## Target Results

OpenOCD identified the same physical probe and Cortex-M4 target, reported
device ID `0x10006421` and 512 KiB Flash, and completed program, verify, and
reset successfully.

Startup reported:

```text
STAGED_IMAGE: NOT READY valid_slots=0 modifying_commands=0 diagnostic=e
FIRMWARE_UPDATE: LOCKED authorization=SERVICE_INPUT_REQUIRED transport=DISABLED diagnostic=e
SPI_NOR: NOT READY staged_storage=DISABLED program_commands=0 erase_commands=0 diagnostic=e
```

The UART `e` snapshot reported:

```text
FIRMWARE_UPDATE: initialized=YES ready=NO authorized=NO state=IDLE result=SUCCESS session=NONE client=0 token=0 slot=NONE progress=0/0 timeout_ms=5000 opens=0/0 writes=0/0 finalize=0/0 abort=0/0 timeouts=0 auth_lost=0 storage_fail=0 internal=0
STAGED_IMAGE: initialized=YES ready=NO conflict=0 phase=IDLE result=NOT_READY target=NONE newest=NONE generation=0/1 progress=0/0 erase=0x000000..0x000000 valid=0 empty=0 uncommitted=0 format=0 semantic=0 metadata_crc=0 media_fail=0
SPI_NOR: initialized=YES ready=NO id=FF-FF-FF status1=0x00 status2=0x00 operation=NONE phase=IDLE result=NONE address=0x000000 length=0 requests=0/0 commands=0/0/0 success=0/0 timeout=0 verify_fail=0 transport_fail=0
```

The unpowered analog input later produced the real
`ANALOG_MEASUREMENT_INVALID` fault. It was not cleared. Safety evidence was:

```text
STATE: FAULT
FAULT: ANALOG_MEASUREMENT_INVALID
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=658 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
```

Raw CAN1 internal loopback passed in 1 ms. The full CAN protocol suite returned
`PRECONDITION FAILED`, correctly preserving the real fault and safe outputs.

## Verdict and Remaining Work

FUC-T001 through FUC-T024: **PASS**. FUC-T025 remains **HIL REQUIRED** because
the current target has neither NOR nor an approved physical service input.

The target result proves that the coordinator is locked and non-modifying on
the current board. It does not prove external-NOR writes, external CAN, update
transport, cryptographic authenticity, boot eligibility, or rollback.
