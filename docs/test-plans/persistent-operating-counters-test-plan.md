# Persistent Operating Counters Test Plan

## Status

Status: EXECUTED 2026-07-18; POPULATED F-RAM HIL REMAINS OPEN

Module: `PersistentOperatingCounters`

## Safety Rules

- On-target diagnostics are read-only.
- No automated target test may enter RUNNING, clear a real fault, or set a
  nonzero output/PWM value.
- Tests that require RUNNING use host fakes or a controlled HIL setup.
- Power interruption and media mutation tests require populated dedicated
  F-RAM hardware and are not run on the current board.

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| POC-T001 | POC-FR-001/002 | Host fake media | Inspect address and operation log | Only eight 128-byte slots in `0x0400-0x07FF` are accessed | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T002 | POC-FR-003/005, POC-SR-001 | Blank ready media | Initialize with each reset cause | No init write; boot and selected reset count become one; boot checkpoint pending | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T003 | POC-FR-003/004 | Valid records with mixed generations | Initialize | Newest record is recovered and next slot/generation are selected | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T004 | POC-FR-003/004, POC-SR-006 | Newest record has bad CRC or missing marker | Initialize | Corrupt/interrupted record is ignored and older valid record is recovered | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T005 | POC-SR-007 | Equal generations with different content | Initialize | Conflict reported; writes disabled | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T006 | POC-SR-007 | Generations exactly half-range apart | Initialize | Ambiguity reported; writes disabled | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T007 | POC-FR-006/007 | Initialized in STANDBY | Observe RUNNING, advance tick, observe STANDBY | Entry/exit increment once and elapsed RUN ms are exact | HOST UNIT TEST | Fake state only | PASS 2026-07-18 |
| POC-T008 | POC-FR-008 | Initialized and observed RUNNING | Advance through 10 s checkpoint | RUN time is folded once and a running checkpoint is scheduled | HOST UNIT TEST | Fake state only | PASS 2026-07-18 |
| POC-T009 | POC-TR-002 | RUN starts before `UINT32_MAX` | Advance tick across wrap | Unsigned elapsed time remains exact | HOST UNIT TEST | Fake tick only | PASS 2026-07-18 |
| POC-T010 | POC-FR-009 | Recover record marked RUNNING | Initialize after simulated reset | Interrupted-RUN count increments once and boot checkpoint is not marked RUNNING | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T011 | POC-FR-010 | Recovered counters at maxima | Apply boot and RUN observations | Counters and accumulated time saturate without wrap | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T012 | POC-SR-006, POC-TR-001 | Pending checkpoint | Call `Process()` once per phase | At most one operation per call; marker invalidated first and committed last | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T013 | POC-FR-012 | Write active | Change observed state before commit | A follow-up snapshot remains pending and captures new state | HOST UNIT TEST | Fake state only | PASS 2026-07-18 |
| POC-T014 | POC-TR-004 | Inject media failure | Advance process and retry ticks | 1 s backoff is honored; writes disable after third consecutive failed attempt | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T015 | POC-FR-003 | Generations near `UINT32_MAX` | Recover and append | Generation wraps with correct serial ordering | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T016 | POC-FR-011 | Any cached state | Request snapshot repeatedly | Snapshot is stable and performs zero media operations | HOST UNIT TEST | No hardware | PASS 2026-07-18 |
| POC-T017 | POC-SR-004 | Counter and fault journal both pending | Execute main-loop storage scheduler | Fault journal advances; counters do not access media that loop | HOST UNIT TEST | No target fault injection | PASS 2026-07-18 |
| POC-T018 | POC-SR-002/003/005 | Missing F-RAM | Boot target and request UART counter status | Not-ready is reported; state/output/PWM remain safe; no storage writes | ON-TARGET MANUAL | Read-only | PASS 2026-07-18 |
| POC-T019 | All build interfaces | Clean source tree | Configure and build host tests and firmware | Warning-free successful builds | BUILD | No hardware | PASS 2026-07-18 |
| POC-T020 | Regression | Existing host suites | Run full CTest suite | All prior suites remain PASS | HOST REGRESSION | No hardware | PASS 2026-07-18 (22/22) |
| POC-T021 | POC-SR-006 | Populated dedicated F-RAM | Remove power at each write phase, reboot | Previous or new complete record recovers; no hybrid record accepted | HIL REQUIRED | Controlled supply; outputs disconnected | NOT RUN |
| POC-T022 | POC-FR-008 | Populated F-RAM, controlled RUN | Reset at varied checkpoint offsets | Recovered time loss stays within documented bound | HIL REQUIRED | Maintenance interlock; loads disconnected | NOT RUN |
| POC-T023 | POC-FR-001/002 | Populated F-RAM | Inspect raw range after several checkpoints | Encoding, rotation, CRC and marker match frozen format | HIL REQUIRED | Read-only dump after test | NOT RUN |

## Commands

Host and firmware build commands will be recorded verbatim in the result
record. Target validation uses the existing OpenOCD configuration and USART2
at 115200 baud. No destructive storage command is exposed by this module.

## Completion Rule

Build and host tests may pass without populated F-RAM. POC-T021 through
POC-T023 remain explicitly HIL REQUIRED and cannot be promoted to PASS from
inspection or internal MCU tests.
