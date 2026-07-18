# CAN Update Host Client Verification — 2026-07-18

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-18 02:15:59 EDT |
| Branch | `feature/can-update-client` |
| Tested commit | `05991a6e7215e7b11aa7e734e29cdca8e41d5848` plus this result document |
| Parent integration | `integration/io-platform` at `7afb7ca` |
| Host | macOS, AppleClang 17.0.0, Python 3.13.7 |
| Target compiler | Arm GNU Toolchain 15.2.Rel1 |
| Build system | CMake 4.4.0, Ninja 1.13.2 |
| Board | NUCLEO-F446RE; not accessed by this host-only feature |
| Target firmware changes | None |

## Commands

Focused host suite:

```bash
PYTHONPATH=tools/can_update \
python3 -m unittest discover \
  -s tools/can_update/tests \
  -t tools/can_update \
  -v
```

Clean target and full host regression:

```bash
cd firmware/Industrial_Controller
cmake -E remove_directory build
cmake -E remove_directory build-host
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
cmake -S tests/host -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

Static and artifact checks:

```bash
git diff --check
arm-none-eabi-size firmware/Industrial_Controller/build/Industrial_Controller.elf
shasum -a 256 firmware/Industrial_Controller/build/Industrial_Controller.elf
```

## Actual Output

Focused suite:

```text
Ran 27 tests in 0.290s
OK
```

The cases exercised exact bundle round trips, every truncation boundary,
header/payload corruption, descriptor semantic failures, maximum 520,192-byte
images, CLI atomic non-overwrite behavior, pre-adapter validation, optional
dependency failure, exact request order, final-block padding, timeout replay,
retry exhaustion, stale responses, malformed frames, unknown results, invalid
ACK progress, BUSY flow control, keepalive, deadline, terminal result refusal,
sequence wrap, KeyboardInterrupt, and best-effort abort.

Full regression:

```text
100% tests passed, 0 tests failed out of 27
Total Test time (real) = 4.68 sec
```

Target build:

```text
Memory region         Used Size  Region Size  %age Used
             RAM:       10560 B       128 KB      8.06%
           FLASH:      120616 B       512 KB     23.01%

text=120504 data=100 bss=10456 dec=131060
ELF SHA-256:
0282675983c14784e4877ef0149f3b56dd8f746109fc45987f97209a55213d09
```

The ELF hash exactly matches the final CAN update-transport image previously
programmed and verified on the identified NUCLEO-F446RE. This feature changes
only host tooling and host-test CMake registration, so redundant flashing and
UART capture were **NOT RUN**. No target behavior is inferred from the host
tool tests.

## Result

| Area | Result |
|---|---|
| `git diff --check` | PASS |
| Python compile/import | PASS |
| Focused bundle/client/CLI suite | PASS — 27 cases |
| Full host CTest regression | PASS — 27/27 executables |
| Clean ARM build | PASS — warning-free output observed |
| Target binary equivalence | PASS — SHA-256 unchanged |
| Target flash/UART | NOT RUN — host-only change; identical verified ELF |
| External CAN staged transfer | HIL REQUIRED |
| Loss/bus-off/reset/authorization HIL | HIL REQUIRED |

## Failure Analysis and Follow-up

No software test or build failure remained. Real application staging is still
blocked by intentionally false target maintenance authorization, absent fitted
external NOR, and lack of a second external CAN node. The next software module
shall freeze cryptographic signing and verification policy before any bundle
can be called authentic or boot-eligible.

