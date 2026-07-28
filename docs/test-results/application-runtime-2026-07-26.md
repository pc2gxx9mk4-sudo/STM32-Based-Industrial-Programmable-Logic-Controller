# Application Runtime Ownership Verification — 2026-07-26

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-26 17:26 EDT |
| Branch | `feature/application-runtime` |
| Documentation commit | `bbd3c31` |
| Implementation commit | `ecccd28` |
| Structural-test commit | `9cd6b21` |
| Parent | `feature/custom-board-profile` at `cb10266` |
| Toolchains | AppleClang 17 host; GNU Arm Embedded GCC 15.2.1; CMake + Ninja |
| Hardware state | No `/dev/cu.usbmodem*` or `/dev/tty.usbmodem*` detected |

## Scope Verified

This run verifies an ownership-only refactor. `Core/Src/main.c` retains the
CubeMX-shaped MCU bootstrap and falls from 1,383 to 221 lines. The new
`app/application_runtime` boundary owns application startup, diagnostics,
safety callbacks, dependency readiness, and one cooperative process iteration.

No GPIO, DMA, UART, CAN, ADC, timer, SPI, interrupt, clock, protocol, linker,
or bootloader implementation file changed in this branch.

## Commands Executed

```bash
git diff --check
python3 firmware/Industrial_Controller/tests/host/application_runtime_structure_test.py

cmake -S firmware/Industrial_Controller/tests/host \
  -B /tmp/ic-app-runtime-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/ic-app-runtime-host --clean-first
ctest --test-dir /tmp/ic-app-runtime-host --output-on-failure

PYTHONPATH=tools/factory_provision \
python3 -m unittest discover \
  -s tools/factory_provision/tests \
  -t tools/factory_provision -v
```

The application was then clean-built for custom and default profiles as direct
Debug and relocated Release images. The bootloader was clean-built for both
profiles. Each used the absolute checked-in ARM toolchain/linker paths and the
frozen Flash origin/length values. Every ELF was passed to
`tools/firmware/check_elf_layout.py` with its exact vector origin.

## Actual Results

| Test | Actual output | Result |
|---|---|---|
| `main.c` size | 221 lines, previously 1,383 | PASS |
| Structural ownership tests | 5 assertions groups passed directly and through CTest | PASS |
| Complete host regression | 48 of 48 tests passed in 10.28 s | PASS |
| Focused factory regression | 19 of 19 tests passed in 6.104 s | PASS |
| Custom direct Debug | Flash span 196,672 B; RAM allocation 14,272 B | PASS |
| Custom relocated Release | Flash span 101,568 B; RAM allocation 14,272 B | PASS |
| Custom bootloader Release | Flash span 34,964 B; RAM allocation 8,824 B | PASS |
| NUCLEO direct Debug | Flash span 192,320 B; RAM allocation 14,048 B | PASS |
| NUCLEO relocated Release | Flash span 99,240 B; RAM allocation 14,048 B | PASS |
| NUCLEO bootloader Release | Flash span 34,820 B; RAM allocation 8,824 B | PASS |
| Six ELF gates | All partition bounds and vector origins exact | PASS |
| CAN RX ownership | Only Dispatcher calls `CanService_TryReceive()` in production | PASS |
| Branch scope | No peripheral, protocol, linker, or bootloader source changed | PASS |
| Target discovery | No matching serial device | NOT RUN — HARDWARE UNAVAILABLE |

## Artifact Hashes

| Artifact | SHA-256 |
|---|---|
| Custom direct Debug ELF | `8a218639f10a98976dbfeb677acf7728fbbf0a0d2150c7a40ed493661452f3cb` |
| Custom relocated Release ELF | `cfb5346c67a4d27d35242be97435249204be97024756015c2427b3cf17c2a215` |
| Custom bootloader Release ELF | `17ec359b03aae8acfd3ccae981c44e4a695059c2d5d4acbd836b8bbd16ab3350` |
| NUCLEO direct Debug ELF | `dd71e056eca79201da90d905e285550d027b2d1a0e116f4c6c0560083b765683` |
| NUCLEO relocated Release ELF | `41e5565277ebbbc5b9b2f33225c01d94b59fd832194e4ee54b0afa33349053f2` |
| NUCLEO bootloader Release ELF | `81a9bfbecb1bb88f71afba5370d8dae19a9745fa1ee920380bc1805f5016408d` |

## Safety Result

No target was accessed and no output-changing test ran. The refactor preserves
the required order: static GPIO/peripheral setup occurs before runtime init;
state/fault/output safety starts before communication; each process iteration
samples safety and analog state before commands; output enforcement precedes
persistent work and watchdog refresh. Processing before runtime initialization
is a no-op.

## Remaining Validation

On-target UART equivalence and physical safe-output observation remain
`HIL REQUIRED`. They shall run only after a uniquely identified suitable board
is connected. The custom assembled PCB additionally requires the frozen
current-limited first-power and field-load-disconnected procedure.

Result: **PASS for SOURCE / HOST / ARM BUILD scope; HIL NOT RUN**.
