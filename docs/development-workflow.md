# Development Workflow

## Purpose

This workflow keeps firmware requirements, implementation, executable evidence,
and Git history aligned. A successful build is necessary but is not sufficient
evidence of correct timing, fail-safe behavior, or hardware operation.

## Working Directories

Run Git commands from the repository root:

```bash
cd ~/Projects/industrial-controller
```

Run CMake, build, flash, and firmware artifact commands from the firmware root:

```bash
cd ~/Projects/industrial-controller/firmware/Industrial_Controller
```

## Branch Model

```text
main
  └── integration/<milestone>
        ├── feature/<module>
        └── fix/<issue>
```

Rules:

1. `main` represents a validated milestone.
2. Each independently reviewable module uses a feature branch.
3. Feature branches are merged with `git merge --no-ff` so the learning history
   remains visible.
4. Branches are not deleted automatically.
5. Published history is not rewritten and force push is not used.
6. A merge to `main` requires explicit user approval after regression testing.
7. Existing user changes are preserved and are never discarded silently.

## Module Sequence

Every module follows this sequence:

1. Audit the branch, working tree, dependencies, and existing behavior.
2. Freeze in-scope and out-of-scope behavior.
3. Write or update requirements.
4. Write or update the design.
5. Freeze the complete test matrix before implementation.
6. Implement the smallest complete module.
7. Run static checks and a clean build.
8. Run every executable software test.
9. Identify the exact hardware before flashing.
10. Run safe UART/internal-loopback or controlled HIL tests.
11. Save actual commands and output in `docs/test-results/`.
12. Update the test-plan execution status.
13. Commit documentation, implementation, tests/fixes, and test evidence in
    reviewable layers.

After every CubeMX regeneration, explicitly re-audit the complete generated
initialization call list. In particular, this project intentionally omits a
direct `MX_IWDG_Init()` call because `WatchdogManager_Init()` owns delayed
watchdog startup. Regeneration must not silently create a second or premature
watchdog initialization path.

## Required Audit Commands

```bash
pwd
git rev-parse --show-toplevel
git branch --show-current
git status --short
git branch --all
git log --oneline --graph --decorate --all -n 30
git diff --stat
git diff
```

Stop automatic modification if the audit reveals unexplained broad changes,
an unrelated branch, unexplained generated-code or linker changes, an
incompatible published protocol conflict, or a destructive operation that was
not authorized.

## Firmware Build

```bash
cd ~/Projects/industrial-controller/firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
arm-none-eabi-size build/Industrial_Controller.elf
```

Before the clean build, run:

```bash
git diff --check
```

Compiler warnings must be reviewed. Warnings are not considered harmless merely
because the linker produced an ELF file.

## Hardware Identification and Flashing

Do not flash solely because a `/dev/cu.usbmodem*` path exists. Confirm that the
connected USB device is the intended ST-LINK/NUCLEO target. If identification is
ambiguous, record the test as `BLOCKED` and do not flash.

Approved flash command:

```bash
openocd \
  -f interface/stlink.cfg \
  -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
```

The diagnostic console uses USART2 through the ST-LINK virtual COM port at
115200 baud.

## Test Result Vocabulary

- `PASS`: the stated command or procedure actually ran and matched the expected
  result.
- `FAIL`: the test ran and did not match the expected result.
- `NOT RUN`: the test was not attempted.
- `BLOCKED`: an external dependency prevented execution.
- `HARDWARE REQUIRED`: the test requires unavailable physical equipment.
- `HIL REQUIRED`: the test requires a controlled hardware-in-the-loop setup.
- `HOST UNIT TEST REQUIRED`: the test requires mocked host-side dependencies.

Code inspection, successful compilation, or an expected-looking implementation
must never be recorded as test `PASS`.

## Safety Rules for Diagnostics

Default on-target diagnostics may inspect state, acquire an idle control lease,
exercise duplicate handling, release the lease, and validate expiration while
the controller remains in STANDBY with requested and applied PWM at zero.

Default diagnostics shall not:

- Enter RUNNING
- Clear an actual fault
- Set nonzero PWM
- Bypass a safety interlock
- Drive an attached load

Those actions require mocked host dependencies or a controlled HIL environment
with a documented maintenance interlock.

## Evidence and Commit Layers

A typical completed module uses these commit layers:

```text
docs: define <module> requirements and design
feat: implement <module>
test: add or update <module> diagnostics
test: record <module> verification results
```

The exact split may be adjusted to keep each commit coherent. `AGENTS.md` is not
included in project commits unless the user explicitly requests it.
