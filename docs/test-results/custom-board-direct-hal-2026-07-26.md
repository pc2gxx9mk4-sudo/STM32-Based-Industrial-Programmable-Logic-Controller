# Custom-Board Direct HAL Verification — 2026-07-26

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-26 17:10 EDT |
| Branch | `feature/custom-board-profile` |
| Tested implementation | `a45a933` plus validation tests `5c9c37c` |
| Target profile | `STM32F446VET6`, LQFP100 custom PCB |
| Development regression | NUCLEO-F446RE / STM32F446RET6 |
| Toolchains | AppleClang 17 host; GNU Arm Embedded `arm-none-eabi-gcc`; CMake + Ninja |
| Hardware state | No `/dev/cu.usbmodem*` or `/dev/tty.usbmodem*` device detected |

## Scope

This run verifies the user-authorized single-tree direct HAL implementation.
It does not use or create a second CubeMX project. The same checked-in `Core`
tree selects the custom or NUCLEO configuration through
`INDUSTRIAL_CUSTOM_BOARD`.

The software evidence covers static pin ownership, safe initial output data,
ADC1 two-rank DMA, eight PWM channels, CAN normal-mode configuration, UART and
SPI integration, interrupt configuration, application/bootloader builds, host
behavior, and exact Flash partition placement. It is not electrical or
on-target evidence for the ordered PCB.

## Commands Executed

```bash
git diff --check

cmake -S firmware/Industrial_Controller/tests/host \
  -B /tmp/ic-direct-hal-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/ic-direct-hal-host --clean-first
ctest --test-dir /tmp/ic-direct-hal-host --output-on-failure

PYTHONPATH=tools/factory_provision \
python3 -m unittest discover \
  -s tools/factory_provision/tests \
  -t tools/factory_provision -v

cmake -S firmware/Industrial_Controller \
  -B /tmp/ic-direct-hal-custom-debug -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/Users/ericlin/Projects/industrial-controller/firmware/Industrial_Controller/cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug \
  -DINDUSTRIAL_CUSTOM_BOARD=ON \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00080000
cmake --build /tmp/ic-direct-hal-custom-debug --clean-first

cmake -S firmware/Industrial_Controller \
  -B /tmp/ic-direct-hal-custom-release -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/Users/ericlin/Projects/industrial-controller/firmware/Industrial_Controller/cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DINDUSTRIAL_CUSTOM_BOARD=ON \
  -DINDUSTRIAL_RELOCATED_APPLICATION=ON \
  -DSTM32_FLASH_ORIGIN=0x08010000 \
  -DSTM32_FLASH_LENGTH=0x00070000
cmake --build /tmp/ic-direct-hal-custom-release --clean-first

cmake -S firmware/Industrial_Controller/bootloader \
  -B /tmp/ic-direct-hal-custom-boot -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/Users/ericlin/Projects/industrial-controller/firmware/Industrial_Controller/cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DINDUSTRIAL_CUSTOM_BOARD=ON \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00010000 \
  -DSTM32_LINKER_SCRIPT=/Users/ericlin/Projects/industrial-controller/firmware/Industrial_Controller/STM32F446XX_FLASH.ld
cmake --build /tmp/ic-direct-hal-custom-boot --clean-first
```

The same three commands were repeated with
`-DINDUSTRIAL_CUSTOM_BOARD=OFF` for NUCLEO regression. Every ELF was checked
with `tools/firmware/check_elf_layout.py` using its exact origin, length, and
vector origin. `arm-none-eabi-nm`, `rg`, and device-node searches were used for
symbol, compile-definition, CAN ownership, and connected-hardware checks.

## Actual Results

| Test | Actual output | Result |
|---|---|---|
| Complete host regression | 47 of 47 tests passed in 9.99 s | PASS |
| Focused factory regression | 19 of 19 tests passed in 6.083 s | PASS |
| Custom direct Debug | Flash span 196,456 B; RAM allocation 14,264 B | PASS |
| Custom relocated Release | Flash span 101,368 B; RAM allocation 14,264 B | PASS |
| Custom bootloader Release | Flash span 34,964 B; RAM allocation 8,824 B | PASS |
| NUCLEO direct Debug | Flash span 192,112 B; RAM allocation 14,048 B | PASS |
| NUCLEO relocated Release | Flash span 99,064 B; RAM allocation 14,048 B | PASS |
| NUCLEO bootloader Release | Flash span 34,820 B; RAM allocation 8,824 B | PASS |
| Six ELF layout gates | Exact direct, relocated, and boot partitions and vector origins | PASS |
| Custom compile boundary | HAL and application objects compile with `INDUSTRIAL_CUSTOM_BOARD=1`; default with `=0` | PASS |
| Custom-only symbols | DMA2 Stream0 handler/init/handle and TIM1 init/handle present only in custom application | PASS |
| Negative configuration tests | Wrong ADC/DMA, timer, and CAN values all rejected | PASS |
| CAN RX ownership | Only `CanDispatcher` calls `CanService_TryReceive()` in production | PASS |
| Whitespace gate | No output | PASS |
| Hardware discovery | No matching serial device | NOT RUN — HARDWARE UNAVAILABLE |

## Artifact Hashes

| Artifact | SHA-256 |
|---|---|
| Custom direct Debug ELF | `bd2772d949ded660bbbcfa3aed5cb05bd60e9402c29bd63d921f4aac2529c4fe` |
| Custom relocated Release ELF | `3bb3d59636cf0de69ac2751f1a804d11361d032b0170c4e75df91fbc4925d0f4` |
| Custom bootloader Release ELF | `17ec359b03aae8acfd3ccae981c44e4a695059c2d5d4acbd836b8bbd16ab3350` |
| NUCLEO direct Debug ELF | `5e94b30cb0043227cae03cd8202769e9d709d6519d44c3a9ca44670e110a7add` |
| NUCLEO relocated Release ELF | `c88189ba594545b5a12c73343756f42937d32b7216a4d938b07cd86cb7514660` |
| NUCLEO bootloader Release ELF | `81a9bfbecb1bb88f71afba5370d8dae19a9745fa1ee920380bc1805f5016408d` |

## Safety Result

No target was flashed and no real output was commanded. Host diagnostics use
fake GPIO/timer registers and cannot enter a physical RUNNING state. The
custom GPIO path writes memory chip-selects high, driver nENBL high, both
low-side commands low, RS-485 direction low, both LEDs low, and all PWM compare
values zero before controlled modules can start. Bootloader startup applies
the same safety-relevant GPIO states before storage access.

## Remaining HIL and Factory Validation

CBF-T015 through CBF-T021 remain `HIL REQUIRED`. Before first custom-board
flash, perform unpowered continuity/short checks and current-limited rail/reset
bring-up with field connectors and loads disconnected. Then verify read-only
startup UART and every zero-output state before authorizing isolated input,
analog, PWM, dummy-load output, external CAN/RS-485, fitted-memory, update,
rollback, and power-interruption tests.

Result: **PASS for BUILD / HOST / STATIC scope; HIL NOT RUN**.
