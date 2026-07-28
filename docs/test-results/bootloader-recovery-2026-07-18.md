# Immutable Bootloader and Recovery Verification — 2026-07-18

## Test Context

- Date/time: 2026-07-18 04:23 EDT
- Branch: `feature/bootloader-recovery`
- Implementation commit: `3faf939`
- Host-test commit: `7573c75`
- Result-record state: documentation pending this record's commit
- Board: one uniquely connected NUCLEO-F446RE / STM32F446RET6
- Target device ID: `0x10006421`
- Target Flash: 512 KiB
- ST-Link: V2J47M34, VID:PID `0483:374B`
- Target voltage: 3.236–3.241 V during identify/program operations
- UART: `/dev/cu.usbmodem1403`, 115200 bit/s
- Arm toolchain: GNU Arm Embedded 15.2.1 (15.2.Rel1)
- Host compiler: Apple Clang 17.0.0
- CMake/Ninja: 4.4.0 / 1.13.2
- OpenOCD: 0.12.0

## Clean Build Commands

```bash
cmake --fresh -S . -B build-clean-direct -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build-clean-direct

cmake --fresh -S . -B build-clean-application -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DINDUSTRIAL_RELOCATED_APPLICATION=ON \
  -DSTM32_FLASH_ORIGIN=0x08010000 \
  -DSTM32_FLASH_LENGTH=0x00070000
cmake --build build-clean-application

cmake --fresh -S bootloader -B build-clean-bootloader -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/gcc-arm-none-eabi.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00010000 \
  -DSTM32_LINKER_SCRIPT="$PWD/STM32F446XX_FLASH.ld"
cmake --build build-clean-bootloader

cmake --fresh -S tests/host -B build-clean-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build-clean-host
ctest --test-dir build-clean-host --output-on-failure
```

## Build Results

| Artifact | Flash region | Used Flash | Used static RAM plus linker reserve | Result |
|---|---:|---:|---:|---|
| Direct development application | `0x08000000–0x0807FFFF` | 179,432 B / 512 KiB | 13,800 B / 128 KiB | PASS |
| Relocated production application | `0x08010000–0x0807FFFF` | 92,040 B / 448 KiB | 13,784 B / 128 KiB | PASS |
| Immutable bootloader | `0x08000000–0x0800FFFF` | 34,756 B / 64 KiB | 8,824 B / 128 KiB | PASS |

There were no product-source warnings. The bootloader keeps `-Werror` on
owned sources and narrowly disables the known unused-parameter warning only
for `stm32f4xx_hal_flash_ex.c`.

Artifact SHA-256 values:

```text
1a54e8c1a1d0b7b64c74f1154afcddd143438c38055fa95dfcda048cf802b218  direct
9be54e93d8408f9ca34881cf440dabda6744c5c5e772961ea2f971909cceb11d  relocated application
08a8ca6bc06afffe81eb44105f8cd030162b2b6dde26e4412de7d4d5825881f6  bootloader
```

## ELF Layout Gate

Command form:

```bash
python3 ../../tools/firmware/check_elf_layout.py <elf> \
  --flash-origin <origin> --flash-length <length> \
  --vector-origin <origin>
```

Actual output:

```text
PASS direct partition=[0x08000000,0x08080000) vector=0x08000000 entry=0x08006B89 span_bytes=179432
PASS application partition=[0x08010000,0x08080000) vector=0x08010000 entry=0x08013981 span_bytes=92040
PASS bootloader partition=[0x08000000,0x08010000) vector=0x08000000 entry=0x0800081D span_bytes=34756
```

## Host Test Result

`ctest --test-dir build-clean-host --output-on-failure` passed all 38 tests.
The six boot/recovery-specific executables cover:

- exact 10,000 ms trial confirmation, every health gate, store failure, and
  unsigned tick wraparound;
- exact sectors 4–7, minimum/unaligned/maximum image programming, final-word
  padding, PVD supply rejection, and every Flash port failure class;
- MSP, Thumb reset, image-start/end, and length vector boundaries;
- real Ed25519 signing/verification with signature-before-first-read behavior,
  maximum 448 KiB streaming, target/key/signature/source/CRC/SHA failures, and
  atomic identity publication;
- exact recovery serialization, erased/uncommitted/format/CRC/semantic states,
  maximum image bounds, every cooperative commit-last power-cut step, and NOR
  fault injection;
- CONFIRMED, INSTALL_PENDING, INSTALLING, TRIAL, ROLLBACK_PENDING, and
  RECOVERY_REQUIRED flows with authentication/program/store/vector/jump
  failures and zero destructive progress after a failed prerequisite;
- counter saturation for all new boot/recovery components.

Result: **PASS**.

## Target Flash and Read-Only UART Result

Only the direct development artifact was flashed:

```bash
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "program build-clean-direct/Industrial_Controller.elf verify reset exit"
```

Actual OpenOCD result:

```text
device id = 0x10006421
flash size = 512 KiB
** Programming Finished **
** Verify Started **
** Verified OK **
** Resetting Target **
```

Read-only UART commands were `e`, `p`, `v`, and `o`. Relevant actual output:

```text
APPLICATION_TRIAL: initialized=YES enabled=NO tracking=NO state=DISABLED result=NOT_TRIAL ... profile=DIRECT_DISABLED
BOOT_METADATA: initialized=YES ready=NO record=NO ... result=NOT_READY ... stores=0/0
IMAGE_VERIFY: initialized=YES ready=NO ... result=NO_TRUSTED_KEY keys=0 ... authentic=0
STATE: FAULT
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: ... CCR=[0,0,0,0] ...
OUTPUT_ENABLE: mode=1 odr=0 software=0
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
```

The FAULT state is expected with the current unfitted/active safety input. No
test entered RUNNING, cleared a fault, or requested nonzero PWM/output.

Result: **PASS for BLR-T024 direct-profile safety regression**.

## Review Gates

- `git diff --check`: PASS.
- Bootloader source contains no `HAL_Delay`, CAN/UART command receiver, ADC,
  PWM/timer initialization, mass erase, option-byte write, or arbitrary target
  address API: PASS.
- The only internal erase adapter accepts sectors 4–7, and the only program
  adapter accepts aligned addresses inside `0x08010000–0x0807FFFF`: PASS.
- `CanDispatcher` remains the only production caller of
  `CanService_TryReceive()`: PASS.
- Existing CAN diagnostic count comes from `total_test_count`; no `tests=7`
  literal was reintroduced: PASS.

## Not Run / Hardware Required

BLR-T025 through BLR-T028 are **HIL REQUIRED / NOT RUN**. The production
bootloader was deliberately not flashed because the current NUCLEO lacks the
specified F-RAM, NOR, external output-enable circuit, provisioned release
public key, controlled supply interruption fixture, and approved option-byte
procedure. Internal loopback or host fakes cannot validate those electrical
conditions.

No external CAN, RS-485, F-RAM, NOR, production trial, actual rollback, target
power-cut, or write-protection claim is made by this record.
