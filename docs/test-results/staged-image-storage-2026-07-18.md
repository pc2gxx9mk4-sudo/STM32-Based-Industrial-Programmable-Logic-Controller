# Staged Image Storage Verification — 2026-07-18

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-18 01:06 EDT |
| Feature branch | `feature/staged-image-storage` |
| Tested implementation tip | `13108b9` plus this result-document update |
| Board | NUCLEO-F446RE, uniquely identified ST-Link serial `0670FF575380535067143052` |
| Target | STM32F446RET6, device ID `0x421`, 512 KiB Flash, 128 KiB SRAM |
| Toolchain | Arm GNU Toolchain 15.2.Rel1, CMake 4.4.0, Ninja 1.13.2, OpenOCD 0.12.0 |
| External NOR | Not fitted |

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

## Actual Results

- `git diff --check`: PASS.
- Clean ARM build: PASS, no warning or error.
- ELF resource use: 106,944 bytes text, 100 bytes data, 9,728 bytes BSS;
  107,044 bytes of Flash and 9,828 bytes of RAM by section totals.
- ELF SHA-256:
  `84bae6d3ad130da9d2458dbbe986794bffdc6207dab4b2cc4d9a6b0553177b51`.
- Full host suite: PASS, 24 of 24 executables.
- Focused staged-image test: PASS, 1,915 assertions.
- Focused persistence-scheduler test: PASS, 31 assertions.
- OpenOCD program/verify/reset: PASS at 3.2396 V.
- Raw CAN1 internal loopback: PASS in 2 ms.
- The safe CAN protocol suite returned `PRECONDITION FAILED` after the
  unpowered PA0 input legitimately latched `ANALOG_UNDERVOLTAGE`. The
  diagnostic did not clear the fault or bypass the safety condition.

The no-device boot and UART `e` snapshot reported:

```text
STAGED_IMAGE: NOT READY valid_slots=0 modifying_commands=0 diagnostic=e
STAGED_IMAGE: initialized=YES ready=NO conflict=0 phase=IDLE result=NOT_READY target=NONE newest=NONE generation=0/1 progress=0/0 erase=0x000000..0x000000 valid=0 empty=0 uncommitted=0 format=0 semantic=0 metadata_crc=0 media_fail=0
SPI_NOR: initialized=YES ready=NO id=FF-FF-FF status1=0x00 status2=0x00 operation=NONE phase=IDLE result=NONE address=0x000000 length=0 requests=0/0 commands=0/0/0 success=0/0 timeout=0 verify_fail=0 transport_fail=0
```

The immediate safety snapshot after the real fault was:

```text
STATE: FAULT
FAULT: ANALOG_UNDERVOLTAGE
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=3381 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
OUTPUT_ENABLE: mode=1 odr=0 software=0
```

## Verdict

SIS-T001 through SIS-T022: **PASS**. The target test demonstrates safe
absent-media behavior, not physical NOR operation. SIS-T023 and SIS-T024
remain **HIL REQUIRED** because no NOR or controlled power-interruption
fixture is attached.

Internal loopback does not validate the external CAN transceiver or physical
bus. No target diagnostic erased/programmed NOR, entered RUNNING, cleared a
real fault, or requested nonzero output.
