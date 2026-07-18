# Boot Metadata and Rollback Policy — 2026-07-18

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-18 03:28:49 EDT |
| Branch | `feature/boot-policy` |
| Tested commit | `7a39a57d6a7665e65fe77517e4895cbe66a7437a` plus this result document |
| Parent integration | `integration/io-platform` at `5b8d197` |
| Target compiler | Arm GNU Toolchain 15.2.Rel1 |
| Build system | CMake 4.4.0; Ninja 1.13.2 |
| Board | NUCLEO-F446RE; ST-Link `0670FF575380535067143052` |
| MCU evidence | STM32F446 device ID `0x10006421`; 512 KiB Flash |
| Target voltage | 3.239609 V reported by ST-Link |
| External memories | Not fitted |

## Commands

Host build and full regression:

```bash
cmake --build firmware/Industrial_Controller/build-host
ctest --test-dir firmware/Industrial_Controller/build-host --output-on-failure
```

Clean target build and artifact checks:

```bash
cd firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
arm-none-eabi-size build/Industrial_Controller.elf
shasum -a 256 build/Industrial_Controller.elf
git diff --check
```

Unique-target probe, flash, verify, and reset:

```bash
openocd \
  -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "init; reset halt; flash probe 0; reset run; shutdown"

openocd \
  -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

Read-only UART inspection:

```bash
picocom --baud 115200 /dev/cu.usbmodem1403
# sent separately: e, p, v, o
```

No RUN, fault-clear, PWM-set, metadata-store, update, reset, or jump command
was sent through the diagnostic console.

## Actual Output

Focused host tests:

```text
Boot policy host tests: PASS assertions=130
Boot metadata store host tests: PASS assertions=1507
Boot metadata counter saturation: PASS
```

The store suite exercised exact media bytes, erased/corrupt/conflicting
records, serial-generation wrap, I/O and verification faults, address bounds,
successor enforcement, and 135 exhaustive write-prefix interruptions,
including a stale valid target record.

Full host regression:

```text
100% tests passed, 0 tests failed out of 32
Total Test time (real) = 1.36 sec
```

Target build:

```text
Memory region         Used Size  Region Size  %age Used
             RAM:       13376 B       128 KB     10.21%
           FLASH:      173376 B       512 KB     33.07%

text=173264 data=100 bss=13272 dec=186636
ELF SHA-256:
91a8997a3dd6ce5cb53aae680343239e98e7dfdc7a6ac357bd38f14e4495f179
```

OpenOCD:

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.239609
Info : [stm32f4x.cpu] Cortex-M4 r0p1 processor detected
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verify Started **
** Verified OK **
** Resetting Target **
```

Relevant UART fields:

```text
BOOT_METADATA: initialized=YES ready=NO record=NO recovered=NO conflict=NO state=UNKNOWN result=NOT_READY index=255 generation=0 loads=0/0 stores=0/0 io=0/0 bytes=0/0 valid=0 empty=0 uncommitted=0 format=0 semantic=0 crc=0 io_fail=0 verify_fail=0
FRAM: initialized=YES ready=NO id=00-00-00-00-00-00-00-00-00 status=0x00 reads=0 writes=0 identity_fail=1 status_fail=0 bounds_fail=0 transport_fail=0 write_enable_fail=0
STATE: FAULT
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=1304 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
```

The absent F-RAM made the metadata store unavailable before any journal
access. The real analog-measurement fault was preserved; all requested,
applied, compare-register, and digital-output values remained zero.

## Result

| Area | Result |
|---|---|
| `git diff --check` | PASS |
| Pure policy and exact successor tests | PASS |
| Commit-last and exhaustive interruption tests | PASS |
| Counter saturation and resource bounds | PASS |
| Full host CTest regression | PASS — 32/32 executables |
| Clean ARM build | PASS — warning-free output observed |
| Unique board identification | PASS |
| Flash/verify/reset | PASS |
| UART absent-media fail-closed inspection | PASS |
| Output safety during target inspection | PASS |
| Fitted F-RAM/NOR power interruption | HIL REQUIRED |
| Relocated image install/trial/confirm/rollback | HIL REQUIRED |

## Failure Analysis and Follow-up

No firmware, build, host-test, flash, or UART diagnostic failure occurred.
Absent F-RAM is expected on this development board and correctly prevents
metadata readiness without writes. The policy module deliberately performs no
internal-Flash operation or automatic boot action. The next module must build
and host-test the immutable bootloader executor, relocated application image,
internal-Flash programming, verified NOR recovery copy, jump validation, and
application health confirmation before the two HIL rows can run.
