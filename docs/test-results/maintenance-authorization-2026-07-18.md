# Physical Maintenance Authorization Verification — 2026-07-18

## Test Identity

- Date/time: 2026-07-18 04:49 EDT
- Branch: `feature/maintenance-authorization`
- Tested source commit: `2d6d202`
- Board: NUCLEO-F446RE, STM32 device ID `0x10006421`, 512 KiB Flash
- ST-Link: V2J47M34, serial `0670FF575380535067143052`
- Target voltage during flash: 3.243 V
- UART: `/dev/cu.usbmodem1403`, 115200 8N1
- Arm toolchain: Arm GNU Toolchain 15.2.Rel1, GCC 15.2.1
- CMake: 4.4.0
- Ninja: 1.13.2
- OpenOCD: 0.12.0

No CubeMX-generated file changed. The current target intentionally binds no
service-button GPIO. The untracked root `AGENTS.md` was not staged or committed.

## Commands

Host tests:

```text
cmake -E remove_directory build-final-host
cmake -S . -B build-final-host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-final-host
ctest --test-dir build-final-host --output-on-failure
```

Application build profiles:

```text
cmake -S . -B build-final-direct -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00080000 \
  -DINDUSTRIAL_RELOCATED_APPLICATION=OFF

cmake -S . -B build-final-relocated -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTM32_FLASH_ORIGIN=0x08010000 \
  -DSTM32_FLASH_LENGTH=0x00070000 \
  -DINDUSTRIAL_RELOCATED_APPLICATION=ON
```

The bootloader was independently configured from `bootloader/` with Flash
origin `0x08000000` and length `0x00010000`. Each build directory was removed
before configuration.

Flash and UART:

```text
openocd -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "adapter speed 1000; program build-maintenance-direct/Industrial_Controller.elf verify reset exit"

picocom --baud 115200 /dev/cu.usbmodem1403
```

Only the direct application was flashed. The production bootloader and
relocated application were not flashed because external memories, a trusted
key, and recovery HIL are absent.

## Actual Results

### Static and Host Verification

- `git diff --check`: PASS
- CTest: **39/39 PASS**
- Maintenance-specific suite: PASS
- CAN protected-RUN maintenance gate: PASS
- Existing firmware-update coordinator suite: PASS
- `CanService_TryReceive()` ownership search: application call remains only in
  `app/src/can_dispatcher.c`; direct service tests are test-only.

### Clean Build and Layout

| Image | Build | Flash | RAM | ELF layout | SHA-256 |
|---|---:|---:|---:|---|---|
| Direct application, Debug | PASS | 183,400 B / 512 KiB | 13,912 B / 128 KiB | origin/vector `0x08000000`, PASS | `72d6d1157d354994535f40633839565fa5b4f6c112a40d44d8d00e85629ceffc` |
| Relocated application, Release | PASS | 94,136 B / 448 KiB | 13,904 B / 128 KiB | origin/vector `0x08010000`, PASS | `c54942860cbd968aaa28674c03abe761684e7cddddfaffbe07cbbf95b1124643` |
| Bootloader, Release | PASS | 34,756 B / 64 KiB | 8,824 B / 128 KiB | origin/vector `0x08000000`, PASS | `08a8ca6bc06afffe81eb44105f8cd030162b2b6dde26e4412de7d4d5825881f6` |

### Flash

The flashed Debug ELF was built from the same tested source in
`build-maintenance-direct` and had SHA-256
`a2617580ce9a2399ac254898be9def69e774341fe3003062ef4dfc46b30dfbd3`.
The different clean-build Debug hash above is caused by debug information
embedding a different build-directory path; both layout gates and source are
identical.

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.242736
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verified OK **
** Resetting Target **
```

### Read-Only UART Evidence

```text
MAINTENANCE: initialized=YES input=UNAVAILABLE raw=INACTIVE debounced=NO inhibit=NO authorized=NO state=DISABLED result=INPUT_UNAVAILABLE elapsed_ms=0/0/0 requests=0 safe_stop=0/0 authorizations=0 revocations=0 timeouts=0 sessions=0 invalid=0
STATE: FAULT
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=590 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
DO0: requested=0 applied=0 on=0 off=0 failures=0
```

The current FAULT is consistent with the unattached development safety/analog
conditions. No RUN, fault-clear, lease mutation, update request, or nonzero PWM
command was issued.

## Result

Software and current-target acceptance is **PASS**. Physical PC13 debounce,
active-low polarity, and full update-session operation remain **HIL REQUIRED**
until the custom-PCB CubeMX profile and external hardware exist.

## Follow-up

1. Preserve the current NUCLEO adapter as unavailable.
2. Add the PC13 active-low read only after the user generates the reviewed
   custom-PCB CubeMX configuration and moves the interlock to PC0.
3. Execute MAU-T021 and MAU-T022 with outputs disconnected and a maintenance
   fixture before enabling production update authorization.
