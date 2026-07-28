# Staged Image Storage Test Plan

## Scope and Safety Rule

Host fake-NOR tests may erase and program simulated media. Current-board target
diagnostics are read-only: they shall not erase/program NOR, clear a fault,
enter RUNNING, or request any output.

Status terms: `PASS`, `FAIL`, `BLOCKED`, `NOT RUN`, and `HIL REQUIRED`.

## Test Matrix

| Test ID | Requirement ID | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| SIS-T001 | 001-004 | Fake NOR contains two blank manifest pages | Initialize | Ready, no valid slots, next generation 1, exactly two reads, no writes | Host unit | Fake/read-only | PASS |
| SIS-T002 | 002-004 | One valid committed manifest | Initialize | Exact fields decoded; slot selected newest; initialization remains read-only | Host unit | Fake/read-only | PASS |
| SIS-T003 | 003 | Records with missing commit, bad magic/version/length/slot/reserved/semantic fields/CRC | Initialize each | Each record ignored and classified without media modification | Host unit | Fake/read-only | PASS |
| SIS-T004 | 004-005 | Two valid generations including wrap, equal, and half-range | Initialize | Newest selected across wrap; equal/half-range fail closed as conflict | Host unit | Fake/read-only | PASS |
| SIS-T005 | 002,020 | Fake read failure on slot A or B | Initialize | Not ready, transport failure recorded, no write | Host unit | Fake/read-only | PASS |
| SIS-T006 | 006-008,021 | Zero/one/two valid slots | Prepare each allowed/forbidden target | Invalid manifest rejected; newest slot preserved; alternate accepted | Host unit | Fake media | PASS |
| SIS-T007 | 008-009,031-032 | Valid minimum image | Complete preparation | Metadata sector plus one data sector erased, no other address touched | Host unit | Fake media | PASS |
| SIS-T008 | 008-009,031-032 | Valid maximum image | Complete preparation | Exactly 128 sectors erased inside target slot; reserved region untouched | Host unit | Fake media | PASS |
| SIS-T009 | 009,020,028 | Erase failure at first/middle/last sector | Advance state machine | FAILED, target invalid, no later erase, at most one transaction/process | Host unit | Fake media | PASS |
| SIS-T010 | 010-013 | Prepared slot | Write valid first/middle/final chunks | Sequential address and page boundaries enforced; caller buffer copied | Host unit | Fake media | PASS |
| SIS-T011 | 010-013,023 | Prepared slot | Null/zero/>256/out-of-order/page-crossing/over-length/busy writes | Rejected before NOR program; progress unchanged | Host unit | Fake media | PASS |
| SIS-T012 | 012,020 | Program failure | Advance write | FAILED, received length and CRC unchanged, target invalid | Host unit | Fake media | PASS |
| SIS-T013 | 014,022 | Incomplete image or CRC mismatch | Finalize | Rejected/FAILED with zero metadata program commands | Host unit | Fake media | PASS |
| SIS-T014 | 014-016 | Complete image and matching CRC | Finalize | Body bytes/CRC exact, commit programmed separately, slot becomes valid | Host unit | Fake media | PASS |
| SIS-T015 | 015,020-021 | Failure during body or commit program | Finalize | Target remains invalid; preserved alternate unchanged | Host unit | Fake media | PASS |
| SIS-T016 | 003,015 | Power cut after every body/commit byte prefix | Reinitialize copied media | No prefix before complete `CMIT` is valid; complete record recovers | Host unit | Fake media | PASS |
| SIS-T017 | 016-018 | Successful commit | Read cached slot/snapshot | Fields/generation/progress exact; no extra media access; no authentication claim | Host unit | Read-only | PASS |
| SIS-T018 | 024,026,030 | Reduced counter maximum and source review | Repeat invalid/failure actions | Counters saturate; fixed buffers; no heap/delay/unbounded loop | Host unit/review | Fake media | PASS |
| SIS-T019 | 020-021,033 | Prepare/write/body active, including NOR busy | Request abort | No new operation starts; at most the active operation finishes; no commit; target invalid; returns IDLE | Host unit | Fake media | PASS |
| SIS-T020 | 029 | Fault, staged, direct NOR, and counter work pending | Run scheduler matrix | Fault first, staged second, direct NOR third, counter last | Host unit | Fake services | PASS |
| SIS-T021 | 001-033 | Complete source tree | `git diff --check`, clean ARM build, full host suite | Warning-free build and no regression | Build | No media | PASS |
| SIS-T022 | 002,019 | Correct NUCLEO without NOR | Flash/reset/UART `e` | Staged storage disabled, no valid slots, zero erase/program commands, safe outputs | Target/manual | Read-only | PASS |
| SIS-T023 | 001-033 | Approved NOR on controlled fixture | Prepare/write/finalize/reboot scratch slot | Physical timing, bytes, recovery, and CS isolation match format | HIL | Dedicated scratch slot | HIL REQUIRED |
| SIS-T024 | 020-021,033 | Approved NOR and power-cut fixture | Interrupt every erase/body/commit phase | Alternate candidate preserved; incomplete target rejected | HIL | Controlled power/load-free | HIL REQUIRED |

## Commands and Evidence

```bash
git diff --check

cd firmware/Industrial_Controller
rm -rf build build-host
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
cmake -S tests/host -B build-host -G Ninja
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

Target work is permitted only after uniquely identifying the STM32F446 board.
The target record shall include storage snapshots and explicit zero modifying
command counts. Physical write tests remain HIL REQUIRED.

Execution evidence for the PASS rows is recorded in
`docs/test-results/staged-image-storage-2026-07-18.md`.
