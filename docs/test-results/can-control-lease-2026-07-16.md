# CAN Control Lease Test Results — 2026-07-16

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-16 22:04–22:08 EDT |
| Branch | `feature/can-control-lease` |
| Commit under test | `750fe5602bef1cfd32d5168add3631e754e21759` |
| Working-tree note | Only untracked `AGENTS.md`; it was excluded from commits and test artifacts |
| Board | NUCLEO-F446RE |
| MCU | STM32F446RET6 / OpenOCD device ID `0x10006421` |
| Debug probe | ST-LINK V2J47M34, VID:PID `0483:374B` |
| Target voltage | 3.234919 V reported by OpenOCD |
| Flash | 512 KiB |
| UART | `/dev/cu.usbmodem1403`, 115200 baud |
| CAN mode | CAN1 internal loopback, 500 kbit/s |
| Compiler | GNU Arm Embedded GCC 15.2.1 |
| Build system | CMake + Ninja, Debug |

Hardware identity was established before flashing from:

- Mounted ST-LINK volume `/Volumes/NOD_F446RE`
- STMicroelectronics `STM32 STLink` USB device
- ST-LINK virtual COM port `/dev/cu.usbmodem1403`
- OpenOCD target detection of a Cortex-M4 STM32F4 device with 512 KiB Flash

## Static Checks

### Commands

```bash
git diff --check
rg -n "CanService_TryReceive\s*\(" firmware/Industrial_Controller
rg -n "HAL_Delay\s*\(|\bmalloc\s*\(|\bcalloc\s*\(|\brealloc\s*\(|\bfree\s*\(" \
  firmware/Industrial_Controller/app \
  firmware/Industrial_Controller/services
```

### Actual result

- `git diff --check`: no output, exit 0
- The only `CanService_TryReceive()` call site was
  `app/src/can_dispatcher.c`; other matches were its declaration, definition,
  and documentation.
- No `HAL_Delay()` or heap API match was found in application or service code.
- The only loop in the Phase 2 lease/protocol/diagnostic implementation is the
  request reserved-byte check, bounded by the eight-byte CAN payload.

Result: **PASS**

## Clean Build

### Command

```bash
cd firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
arm-none-eabi-size build/Industrial_Controller.elf
```

### Expected result

- Configure and build exit successfully.
- All Phase 2 modules compile and link.
- No compiler warning is emitted under the project `-Wall` flags.
- `Industrial_Controller.elf` is generated.

### Actual output summary

```text
[53/53] Linking C executable Industrial_Controller.elf
Memory region         Used Size  Region Size  %age Used
             RAM:        2928 B       128 KB      2.23%
           FLASH:       43344 B       512 KB      8.27%

   text    data     bss     dec     hex filename
  43232     100    2828   46160    b450 build/Industrial_Controller.elf
```

Compiler warnings: none observed.

Result: **PASS**

## Flash and Verify

### Command

```bash
openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

### Expected result

The identified target is programmed, verified, and reset without error.

### Actual output

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.234919
Info : [stm32f4x.cpu] Cortex-M4 r0p1 processor detected
** Programming Started **
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verify Started **
** Verified OK **
** Resetting Target **
```

Result: **PASS**

## UART Safety Preconditions

### Commands

```text
p
d
v
```

### Expected result

The controller is in STANDBY with no active fault and both requested and applied
PWM equal to zero before any automatic protocol diagnostic starts.

### Actual output

```text
STATE: STANDBY
FAULT: NONE
PWM: ready=YES requested=0% applied=0%
TIM1: CNT=150 ARR=4199 CCR1=0 CEN=1 CC1E=1 MOE=1 PA8_MODE=2 PA8_AF=1
```

Result: **PASS**

## Raw CAN Internal Loopback

### Test command

```text
k
```

### Expected result

The raw loopback frame is transmitted and returned through CAN1 internal
loopback without blocking the main loop.

### Actual output

```text
CAN_TEST: SENT
CAN_TEST: PASS duration=2 ms
```

The periodic `STATUS: alive` output continued.

Result: **PASS**

## CAN Protocol Phase 1 + Phase 2 Diagnostic

### Test command

```text
g
```

### Expected result

- UART obtains the test count from the diagnostic snapshot.
- All seven Phase 1 cases remain present.
- All fourteen safe Phase 2 cases pass.
- The suite does not enter RUNNING, clear a fault, or request nonzero PWM.

### Actual output

```text
CAN_PROTOCOL_TEST: STARTED tests=21
CAN_PROTOCOL_TEST: PASS tests=21/21 duration=164 ms
```

The diagnostic covered:

- Phase 1 framing and validation cases
- 5000 ms acquisition and authorized LE16 response layout
- Identical duplicate response replay
- Same-client/same-sequence conflict rejection
- Competing-client busy response
- Invalid-token and valid KEEPALIVE
- Release and post-release ownership rejection
- Zero-duration default resolution to 1000 ms
- 99 ms and 5001 ms rejection
- 100 ms lease acquisition and timeout invalidation

Result: **PASS**

## Post-Test Safety State

### Commands

```text
p
d
v
```

### Actual output

```text
STATE: STANDBY
FAULT: NONE
PWM: ready=YES requested=0% applied=0%
TIM1: CNT=1908 ARR=4199 CCR1=0 CEN=1 CC1E=1 MOE=1 PA8_MODE=2 PA8_AF=1
```

The test left no active control lease observable through the suite completion
checks, no fault, no nonzero PWM target, and no applied output.

Result: **PASS**

## Overall Result

| Area | Result |
|---|---|
| Static ownership and blocking checks | PASS |
| Clean ARM GCC build | PASS |
| ST-LINK flash and verify | PASS |
| UART safe preconditions | PASS |
| Raw CAN internal loopback | PASS |
| CAN protocol diagnostic | PASS — 21/21 |
| Safe postconditions | PASS |

Overall executable Phase 2 result: **PASS**

## Not Run / Remaining Validation

The following claims were not made and remain explicitly unverified:

- Nonzero requested/applied PWM immediate shutdown:
  `HOST UNIT TEST REQUIRED` or controlled `HIL REQUIRED`
- RUN with inactive/active safety interlock: `HIL REQUIRED`
- Remote clearing of a real physical fault: `HOST UNIT TEST REQUIRED` or
  controlled `HIL REQUIRED`
- Nonzero SET_PWM_DUTY response and ramp behavior: `HIL REQUIRED`
- Response-queue exhaustion with command execution instrumentation:
  `HOST UNIT TEST REQUIRED`
- Duplicate RUN execution count: `HOST UNIT TEST REQUIRED`
- HAL tick wraparound boundaries: `HOST UNIT TEST REQUIRED`
- External CAN transceiver, CANH/CANL, termination, second-node arbitration,
  bus-off, recovery, and EMC: `HARDWARE REQUIRED`

## Failure Analysis and Follow-Up

No executable build, flash, raw-loopback, or safe protocol-diagnostic failure
occurred in this run.

Follow-up action: retain the unsafe command and nonzero-output cases as
host/HIL gates, review the feature branch, and do not merge to `main` until the
user explicitly approves the integration step.
