# Custom-Board Firmware Profile Test Result — 2026-07-26

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-26 15:14:29 EDT |
| Branch | `feature/custom-board-profile` |
| Starting commit | `cc112c3` plus documented working-tree implementation |
| Development target | NUCLEO-F446RE / STM32F446RET6 |
| Custom target | Purchased STM32F446VET6 LQFP100 PCB |
| ARM compiler | Arm GNU Toolchain 15.2.1 |
| Host compiler | AppleClang 17.0.0 |
| CMake / Ninja | 4.4.0 / 1.13.2 |
| Python | 3.13.7 |
| Connected hardware | None; no `/dev/cu.usbmodem*` device was present |

## Commands

```bash
cmake -S firmware/Industrial_Controller/tests/host \
  -B /tmp/industrial-controller-custom-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/industrial-controller-custom-host --clean-first
ctest --test-dir /tmp/industrial-controller-custom-host --output-on-failure

PYTHONPATH=tools/factory_provision \
python3 -m unittest discover \
  -s tools/factory_provision/tests \
  -t tools/factory_provision -v

cmake -S firmware/Industrial_Controller \
  -B /tmp/ic-custom-default-direct -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/firmware/Industrial_Controller/cmake/gcc-arm-none-eabi.cmake" \
  -DCMAKE_BUILD_TYPE=Debug \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00080000
cmake --build /tmp/ic-custom-default-direct --clean-first

cmake -S firmware/Industrial_Controller \
  -B /tmp/ic-custom-default-relocated -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/firmware/Industrial_Controller/cmake/gcc-arm-none-eabi.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DINDUSTRIAL_RELOCATED_APPLICATION=ON \
  -DSTM32_FLASH_ORIGIN=0x08010000 \
  -DSTM32_FLASH_LENGTH=0x00070000
cmake --build /tmp/ic-custom-default-relocated --clean-first

cmake -S firmware/Industrial_Controller/bootloader \
  -B /tmp/ic-custom-default-boot -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/firmware/Industrial_Controller/cmake/gcc-arm-none-eabi.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00010000 \
  -DSTM32_LINKER_SCRIPT="$PWD/firmware/Industrial_Controller/STM32F446XX_FLASH.ld"
cmake --build /tmp/ic-custom-default-boot --clean-first

python3 tools/firmware/check_elf_layout.py <elf> \
  --flash-origin <origin> \
  --flash-length <length> \
  --vector-origin <origin>

cmake -S firmware/Industrial_Controller \
  -B /tmp/industrial-controller-custom-missing -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/firmware/Industrial_Controller/cmake/gcc-arm-none-eabi.cmake" \
  -DCMAKE_BUILD_TYPE=Debug \
  -DINDUSTRIAL_CUSTOM_BOARD=ON

git diff --check
```

The `$PWD` expansions above are the absolute toolchain/linker paths used by the
executed commands.

## Actual Results

| Test | Actual output | Result |
|---|---|---|
| Complete host regression | 47 of 47 tests passed in 9.81 s | PASS |
| Focused factory tests | 19 tests passed | PASS |
| Development direct Debug | Flash span 192,112 B; RAM allocation 14,048 B | PASS |
| Development relocated Release | Flash span 99,064 B; RAM allocation 14,048 B | PASS |
| Development bootloader Release | Flash span 34,820 B; RAM allocation 8,824 B | PASS |
| Direct ELF gate | `[0x08000000,0x08080000)`, vector `0x08000000` | PASS |
| Relocated ELF gate | `[0x08010000,0x08080000)`, vector `0x08010000` | PASS |
| Bootloader ELF gate | `[0x08000000,0x08010000)`, vector `0x08000000` | PASS |
| Missing custom generated tree | CMake stopped with `The STM32F446VET6 custom CubeMX profile is not generated` | PASS — expected fail-closed behavior |
| Whitespace gate | No output | PASS |
| CAN RX ownership search | Only `CanDispatcher` calls `CanService_TryReceive()` in production code | PASS |

The custom host coverage exercised four-input mapping, two-output DRV8803
enable/fault behavior, two-rank ADC DMA publication, eight TIM8/TIM1 PWM
channels, service input, status/fault LEDs, exact factory profile identity, and
wrong generated ADC/timer/CAN configuration rejection. CAN protocol 1.0 wire
definitions were unchanged.

## Not Run / Blocked

The custom generated directory and VET6 `.ioc` were absent. Therefore custom
direct, relocated, and bootloader ARM builds are `BLOCKED — USER CUBEMX
REQUIRED`; no custom ELF exists yet. This is not replaced by a fake-host PASS.

No board or serial device was connected. Flashing, UART startup, external CAN,
RS-485, fitted F-RAM/NOR, service button, 24 V I/O, analog calibration, eight
physical PWM outputs, watchdog/reset, update/recovery, and power-interruption
tests are `NOT RUN — HIL REQUIRED`.

## Safety Result

No target write or output-changing action occurred. Automated tests did not
enter a real RUNNING state, clear a real fault, assert a physical digital
output, or set nonzero physical PWM. The custom output adapter retains false
requests by default, and all tested fault/not-permitted paths synchronously
disable the shared driver and command both outputs safe.

## Follow-Up

The user must generate the exact separate CubeMX project described in
`docs/io/stm32f446ve-cubemx-checklist.md`. The complete generated diff must be
reviewed before the custom ARM builds, first flash, or HIL matrix can proceed.

## Historical Supersession

Later on 2026-07-26, the user explicitly authorized checked-in direct HAL
configuration and rejected a second CubeMX project. This record remains an
accurate pre-authorization baseline; its CubeMX blocker and follow-up are
superseded by `custom-board-direct-hal-2026-07-26.md`.
