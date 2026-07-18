# CAN Update Transport Verification — 2026-07-18

## Test Context

| Item | Value |
|---|---|
| Date | 2026-07-18 EDT |
| Branch | `feature/can-update-transport` |
| Firmware tip | `1274025` plus result-document updates |
| Board | NUCLEO-F446RE, ST-Link serial `0670FF575380535067143052` |
| MCU | STM32F446RET6, device ID `0x10006421`, 512 KiB Flash |
| Final flash voltage | 3.234919 V |
| External CAN/NOR/service input | Not fitted / not fitted / not configured |
| Toolchain | Arm GNU 15.2.Rel1, CMake 4.4.0, Ninja 1.13.2, OpenOCD 0.12.0 |

## Commands

```bash
git diff --check
rg -n "CanService_TryReceive\\s*\\(" \
  firmware/Industrial_Controller/app \
  firmware/Industrial_Controller/services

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
- Linker budget: 120,616 bytes Flash (23.01%) and 10,560 bytes RAM (8.06%).
- Section totals: 120,504 bytes text, 100 bytes data, 10,456 bytes BSS.
- Final ELF SHA-256:
  `0282675983c14784e4877ef0149f3b56dd8f746109fc45987f97209a55213d09`.
- Full host regression: PASS, 26 of 26 executables.
- Focused CAN update transport: PASS, 2,878 assertions.
- Focused CAN service/filter: PASS, 158 assertions.
- Receive ownership search: the only application call to
  `CanService_TryReceive()` remains in `can_dispatcher.c`.

Focused coverage includes every control opcode and result class, all 29
descriptor blocks and explicit little-endian fields, final descriptor/image
padding, 24-bit maximum-index rejection, full and short 256-byte page flushes,
2,878 byte/call/state assertions, coordinator timeout/authorization/storage
failure mapping, exact control/data duplicate replay, conflict detection,
four-entry queue overflow, retained TX retry, loopback-response observation,
and counter saturation. The CAN service test verifies the exact three-ID
16-bit list filter, duplicate/invalid configuration rejection, remote-frame
rejection, and prior bus-off recovery behavior.

Existing CAN control protocol host coverage passed unchanged, including its
frozen response layouts, Phase 1 behavior, Phase 2 lease, and dispatcher
ownership. The application protocol version remains `0x10`; the staging
protocol is separate and the bootloader `0x600–0x67F` range remains unused.

## Target Results

OpenOCD reported the same physical target, device ID `0x10006421`, 512 KiB
Flash, and completed final program/verify/reset successfully.

Final startup evidence:

```text
FIRMWARE_UPDATE: LOCKED authorization=SERVICE_INPUT_REQUIRED coordinator=READY diagnostic=e
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_TELEMETRY: READY status=100ms analog=500ms diagnostic=1000ms
CAN_UPDATE: READY protocol=1.0 mode=STOP_AND_WAIT authorization=LOCKED diagnostic=e
CAN_DISPATCHER: READY
```

Read-only UART `e` evidence:

```text
CAN_UPDATE: initialized=YES ready=YES state=IDLE result=OK session=NONE client=0 token=0 slot=255 descriptor=0/114 image=0/0 page=0 next=0/0 queue=0 requests=0/0 accepted=0/0 duplicates=0 conflicts=0 drops=0 tx=0/0/0 observed=0
FIRMWARE_UPDATE: initialized=YES ready=NO authorized=NO state=IDLE result=SUCCESS session=NONE client=0 token=0 slot=NONE progress=0/0 timeout_ms=5000 opens=0/0 writes=0/0 finalize=0/0 abort=0/0 timeouts=0 auth_lost=0 storage_fail=0 internal=0
STAGED_IMAGE: initialized=YES ready=NO conflict=0 phase=IDLE result=NOT_READY target=NONE newest=NONE generation=0/1 progress=0/0 erase=0x000000..0x000000 valid=0 empty=0 uncommitted=0 format=0 semantic=0 metadata_crc=0 media_fail=0
SPI_NOR: initialized=YES ready=NO id=FF-FF-FF status1=0x00 status2=0x00 operation=NONE phase=IDLE result=NONE address=0x000000 length=0 requests=0/0 commands=0/0/0 success=0/0 timeout=0 verify_fail=0 transport_fail=0
```

The final image passed raw CAN1 internal loopback in 1 ms. The unpowered analog
input's real `ANALOG_MEASUREMENT_INVALID` fault was not cleared. Output evidence
remained:

```text
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=2244 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

The full on-target control protocol suite remained correctly blocked by its
real-fault precondition. It did not clear the fault or bypass output safety.

## Verdict and Remaining Work

CUT-T001 through CUT-T026: **PASS**. CUT-T027 and CUT-T028 remain
**HIL REQUIRED** because the current board has no transceiver, NOR, physical
maintenance input, second CAN node, or controlled interruption fixture.

Internal loopback does not prove external CAN signaling, filtering under real
bus traffic, throughput, termination, bus-off, or update timing. No target
update frame was injected and no modifying operation was requested.
