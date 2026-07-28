# Bare-Metal Software Freeze Verification — 2026-07-28

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-28 17:06 EDT |
| Branch | `feature/baremetal-freeze` |
| Tested commit | `e6c4a92` |
| Documentation cleanup | `27a88dc` |
| Architecture README | `e6c4a92` |
| Development profile | NUCLEO-F446RE / STM32F446RET6 |
| Custom profile | STM32F446VET6 LQFP100 ordered PCB |
| Host compiler | AppleClang 17.0.0 |
| ARM compiler | GNU Arm Embedded 15.2.1 |
| Build tools | CMake 4.4.0; Ninja 1.13.2 |
| Test runtime | Python 3.13.7 |
| Connected hardware | No ST-LINK, NUCLEO, STM32, or usbmodem candidate detected |

## Scope

This is the publication gate for the complete bare-metal software baseline. It
checks documentation hygiene, repository safety, native behavior, factory
tooling, both MCU profiles, all three firmware placements, exact ELF layout,
and the single CAN receive-owner rule. It does not convert a host/build result
into custom-PCB electrical evidence.

## Commands Executed

```bash
git diff --check

rg -l --hidden \
  --glob '!.git/**' \
  --glob '!**/build*/**' \
  --glob '!node_modules/**' \
  '(BEGIN[[:space:]].*PRIVATE KEY|github_pat_[A-Za-z0-9_]+|ghp_[A-Za-z0-9]+|AKIA[0-9A-Z]{16})' .

cmake -S firmware/Industrial_Controller/tests/host \
  -B /tmp/industrial-controller-freeze-host-20260728 \
  -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/industrial-controller-freeze-host-20260728 --clean-first
ctest --test-dir /tmp/industrial-controller-freeze-host-20260728 \
  --output-on-failure

PYTHONDONTWRITEBYTECODE=1 \
PYTHONPATH=tools/factory_provision \
python3 -m unittest discover \
  -s tools/factory_provision/tests \
  -t tools/factory_provision -v
```

The application was configured and clean-built six ways:

| Profile | Image | Build type | Custom option | Flash origin / length |
|---|---|---|---|---|
| RET6 | Direct application | Debug | `OFF` | `0x08000000 / 0x00080000` |
| RET6 | Relocated application | Release | `OFF` | `0x08010000 / 0x00070000` |
| RET6 | Bootloader | Release | `OFF` | `0x08000000 / 0x00010000` |
| VET6 | Direct application | Debug | `ON` | `0x08000000 / 0x00080000` |
| VET6 | Relocated application | Release | `ON` | `0x08010000 / 0x00070000` |
| VET6 | Bootloader | Release | `ON` | `0x08000000 / 0x00010000` |

Application configurations used the checked-in
`cmake/gcc-arm-none-eabi.cmake`. Relocated builds set
`INDUSTRIAL_RELOCATED_APPLICATION=ON`. Bootloader configurations used the
checked-in `STM32F446XX_FLASH.ld`. Each resulting ELF was checked with:

```bash
python3 tools/firmware/check_elf_layout.py \
  --flash-origin <origin> \
  --flash-length <length> \
  --vector-origin <origin> \
  <elf>
```

Read-only target discovery used `/dev` usbmodem enumeration and macOS USB
identity output. No OpenOCD, flash, reset, UART, RUN, fault-clear, output, or
PWM command was issued.

## Actual Results

| Gate | Actual output | Result |
|---|---|---|
| Whitespace | `git diff --check` produced no output | PASS |
| Publication secret patterns | No private-key marker, GitHub token prefix, or AWS access-key pattern found outside ignored build content | PASS |
| Native regression | 48 of 48 CTest tests passed in 10.75 s | PASS |
| Factory regression | 19 of 19 tests passed in 0.910 s | PASS |
| RET6 direct Debug | Flash 192,320 B; RAM 14,048 B | PASS |
| RET6 relocated Release | Flash 99,240 B; RAM 14,048 B | PASS |
| RET6 bootloader Release | Flash 34,820 B; RAM 8,824 B | PASS |
| VET6 direct Debug | Flash 196,672 B; RAM 14,272 B | PASS |
| VET6 relocated Release | Flash 101,568 B; RAM 14,272 B | PASS |
| VET6 bootloader Release | Flash 34,964 B; RAM 8,824 B | PASS |
| ELF gates | All six vectors and load spans remained inside their exact partitions | PASS |
| CAN receive ownership | `can_dispatcher.c` is the only production caller of `CanService_TryReceive()` | PASS |
| Hardware discovery | No usbmodem node or matching USB identity | NOT RUN — HARDWARE UNAVAILABLE |
| Flash and UART diagnostic | No uniquely identified target | NOT RUN — HARDWARE UNAVAILABLE |

## Artifact Hashes

| Artifact | SHA-256 |
|---|---|
| RET6 direct Debug ELF | `eb45fcccc4a429b2776b746953250a740a90c0efb64282e550875ff712c733c4` |
| RET6 relocated Release ELF | `41e5565277ebbbc5b9b2f33225c01d94b59fd832194e4ee54b0afa33349053f2` |
| RET6 bootloader Release ELF | `81a9bfbecb1bb88f71afba5370d8dae19a9745fa1ee920380bc1805f5016408d` |
| VET6 direct Debug ELF | `d2a60e22f38cd093fb01ec83af9c1c407d74bdae445073068e87b9bc322e6d5e` |
| VET6 relocated Release ELF | `cfb5346c67a4d27d35242be97435249204be97024756015c2427b3cf17c2a215` |
| VET6 bootloader Release ELF | `17ec359b03aae8acfd3ccae981c44e4a695059c2d5d4acbd836b8bbd16ab3350` |

## Tool Invocation Correction

The first six configured build invocations passed Ninja `-q`. Ninja 1.13.2
accepts only `--quiet`, so it rejected the option before compiling any source.
The same configured directories were immediately rerun with
`cmake --build <dir> --clean-first -- --quiet`; all six builds then passed.
This was a command-line compatibility error, not a firmware failure.

## Safety Result

No physical target or load was accessed. Native tests use fake registers and
cannot energize hardware. The verified software paths retain zero-output boot,
immediate safe-off, maintenance inhibit, CAN lease ownership, bounded queues,
fail-closed storage/authentication behavior, and watchdog-last loop ordering.

## Integration Regression

The feature histories were merged with `--no-ff` in dependency order:

| Merge | Commit |
|---|---|
| `feature/custom-board-profile` into `integration/io-platform` | `83192fe` |
| `feature/application-runtime` into `integration/io-platform` | `2fdfc84` |
| `feature/baremetal-freeze` into `integration/io-platform` | `bc7e2a3` |

`git diff feature/baremetal-freeze..integration/io-platform` produced no
output after these merges. The integration commit was nevertheless tested
again: 48/48 CTest passed in 11.13 s, 19/19 factory tests passed in 1.528 s,
all six images clean-built with the same Flash/RAM sizes, and all six exact ELF
layout gates passed. No physical target was present or accessed.

## Remaining Validation

Custom-board first power, external CAN/RS-485, protected field I/O, fitted
memories, real signed update/recovery, power interruption, and final
environmental/EMC/reliability work remain HIL, factory, or release-process
requirements. They are not implied by this PASS.

Result: **PASS for PUBLICATION / SOURCE / HOST / ARM BUILD scope; TARGET HIL NOT RUN**.
