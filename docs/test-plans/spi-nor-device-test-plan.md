# SPI NOR Device Test Plan

## Scope and Safety Rule

This plan verifies the low-level W25Q128JV SPI NOR foundation. Automated target
diagnostics are read-only. No on-target test may enter RUNNING, clear a real
fault, set nonzero PWM, enable output loads, program NOR, or erase NOR.

Status terms: `PASS`, `FAIL`, `BLOCKED`, `NOT RUN`, `HOST UNIT TEST REQUIRED`,
and `HIL REQUIRED`.

## Test Matrix

| Test ID | Requirement ID | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| NOR-T001 | 001-004 | Fake supported device, erased/unprotected/idle | Initialize | JEDEC `EF 40 18` and status accepted; ready; no write command | Host unit | Read-only | PASS |
| NOR-T002 | 002,004 | Wrong, short, floating-High, and floating-Low identity cases | Initialize each case | Not ready; no WREN/program/erase/status write | Host unit | Read-only | PASS |
| NOR-T003 | 003-004 | BUSY, WEL, BP, CMP, or SUS set individually | Initialize each case | Every unsafe status is rejected without modifying status | Host unit | Read-only | PASS |
| NOR-T004 | 005 | Ready and idle | Read at first/last valid ranges and lengths 1/256 | Exact `0x03` command/address and data returned | Host unit | Read-only | PASS |
| NOR-T005 | 005 | Ready or not ready | Null, zero, >256, out-of-range, overflow, busy reads | Every invalid read rejected before media access | Host unit | Read-only | PASS |
| NOR-T006 | 006,012-013 | Ready, erased bytes | Start valid 1-byte and 256-byte page programs | Request copied; second start/read rejected while active | Host unit | Fake media only | PASS |
| NOR-T007 | 006,021 | Ready | Page-crossing, zero, >256, null, and out-of-range program | Rejected; no WREN or program | Host unit | Fake media only | PASS |
| NOR-T008 | 007-008 | Existing fake byte contains zero bit | Request a 0-to-1 transition | Precheck failure before WREN; media unchanged | Host unit | Fake media only | PASS |
| NOR-T009 | 008,024-026 | Valid fake program request | Advance one process call at a time | Precheck, WREN, WEL, program, BUSY polls, and verify occur in order; max one transaction/call | Host unit | Fake media only | PASS |
| NOR-T010 | 008,016,021 | WEL remains clear or transport fails in each phase | Advance operation | No later program when WEL fails; active transport failure fails closed and deselects bus | Host unit | Fake media only | PASS |
| NOR-T011 | 008,016 | Fake device corrupts program result | Complete operation | Readback mismatch reported; not ready | Host unit | Fake media only | PASS |
| NOR-T012 | 009 | Ready | Aligned first/last sector plus unaligned/out-of-range cases | Valid requests accepted; invalid requests issue no WREN/erase | Host unit | Fake media only | PASS |
| NOR-T013 | 010,024-026 | Valid fake erase request | Advance operation | WREN/WEL/erase/poll plus sixteen 256-byte erase-verification reads; max one transaction/call | Host unit | Fake media only | PASS |
| NOR-T014 | 010,016 | One fake erased byte remains programmed | Complete erase | Full-sector verification detects mismatch and fails closed | Host unit | Fake media only | PASS |
| NOR-T015 | 017-019,025 | Device remains BUSY; ticks near wrap | Advance page and erase across wrap | Poll no faster than 1 ms; page fails at 10 ms and erase at 1000 ms | Host unit | Fake media only | PASS |
| NOR-T016 | 011 | All host scenarios | Inspect recorded opcodes | No chip erase or status-register-write opcode appears | Host unit | Fake media only | PASS |
| NOR-T017 | 014,022 | Counter maximum reduced by test define | Repeated invalid/error actions | Snapshot remains stable and counters saturate | Host unit | No media | PASS |
| NOR-T018 | 023,028 | Fault journal, NOR, and counter work all pending | Run scheduler cases | Fault first, then NOR, then counter; observation still runs | Host unit | Fake services | PASS |
| NOR-T019 | 020,027 | Source inspection and clean build | Build with warnings enabled | No heap/delay/ISR path; fixed buffers; warning-free link | Build/review | No media | PASS |
| NOR-T020 | 001-004,015 | Correct NUCLEO, no physical NOR fitted | Flash/reset and capture UART storage status | NOR is NOT_READY; identity reflects absent bus; zero program/erase requests | Internal-loopback/manual | Read-only; no loads | PASS |
| NOR-T021 | 023 | Correct NUCLEO, no physical NOR fitted | Run safe UART/CAN regression | Safe outputs remain off; Phase 1/2 CAN and UART diagnostics regress | Internal-loopback/manual | Never command RUN/PWM | BLOCKED: raw CAN PASS; protocol suite safety-gated by active analog fault |
| NOR-T022 | 001-010 | Selected NOR fitted to isolated fixture/custom PCB | Probe, program scratch page, erase scratch sector, readback | Identity/status, program timing, erase timing, and readback match requirements | HIL | Dedicated scratch sector only | HIL REQUIRED |
| NOR-T023 | 016-019 | Selected NOR fitted; controlled SPI fault/power interruption | Interrupt program/erase and reboot | Failure is detected; no unsafe boot or automatic destructive recovery | HIL | No production image; controlled power | HIL REQUIRED |
| NOR-T024 | 001-028 | Four-layer PCB prototype | Temperature/voltage/cycle and shared-bus coexistence test | Reliable operation over approved conditions; no CS contention | HIL | Engineering prototype only | HIL REQUIRED |

## Commands and Evidence to Capture

```bash
git diff --check

cd firmware/Industrial_Controller
rm -rf build
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build

rm -rf build-host
cmake -S tests/host -B build-host -G Ninja
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

When exactly one correct NUCLEO-F446RE is identified:

```bash
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "program build/Industrial_Controller.elf verify reset exit"
picocom --baud 115200 /dev/cu.usbmodemXXXX
```

The result record must include the actual host assertion totals, ARM image
sizes, target identification, flash verification, UART output, and explicit
separation between absent-device safety evidence and physical-NOR HIL.

## Execution Record

Executed on 2026-07-18. See
`docs/test-results/spi-nor-device-2026-07-18.md` for commands, host assertion
totals, target identity, flash verification, UART output, the active analog
fault block, and remaining destructive HIL work.
