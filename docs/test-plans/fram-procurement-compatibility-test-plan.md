# F-RAM Procurement Compatibility Test Plan

## Document Status

Status: SOFTWARE VERIFIED; PHYSICAL HIL OPEN

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FPC-T001 | 001,003 | Fake bus, CY ID | Initialize | Ready; CY model; RDID then RDSR | host unit | Read-only fake bus | PASS |
| FPC-T002 | 001,003 | Fake bus, FM ID | Initialize | Ready; FM model; RDID then RDSR | host unit | Read-only fake bus | PASS |
| FPC-T003 | 002 | Each identity byte altered | Initialize | Unknown/not ready; RDID only; no write opcode | host unit | Read-only fake bus | PASS |
| FPC-T004 | 003,004 | All enum values plus invalid | Stringify/snapshot | Stable English names; invalid is `UNKNOWN` | host unit | None | PASS |
| FPC-T005 | 005–007 | Each supported model ready | Read/write boundaries | Existing exact command/address/status behavior | host unit | Fake media only | PASS |
| FPC-T006 | 006 | Protected/WEL status | Initialize | Not ready; protection unchanged | host unit | Fake bus | PASS |
| FPC-T007 | 008 | Source and target build | Static review/build | No heap/delay/ISR/output changes; warning-free | static/build | No actuation | PASS |
| FPC-T008 | 009 | Host build | Full CTest | All tests pass | host regression | No hardware | PASS (42/42) |
| FPC-T009 | 009 | ARM toolchain | Clean direct/relocated/boot builds | All artifacts link and image gates pass | build | Do not flash relocated image | PASS (5 profiles) |
| FPC-T010 | 009 | Working tree | `git diff --check` and architecture searches | Clean; Dispatcher remains sole CAN RX owner | static | None | PASS |
| FPC-T011 | 004 | Correct NUCLEO, no F-RAM | Flash/reset/UART `e` | Unknown/not ready; no write command; outputs safe | target/manual | Existing board only | PASS |
| FPC-T012 | 010 | Fitted CY device | Boot/read/write scratch | Exact CY model and approved behavior | HIL REQUIRED | Isolated scratch range | HIL REQUIRED |
| FPC-T013 | 010 | Fitted FM device | Boot/read/write scratch | Exact FM model and approved behavior | HIL REQUIRED | Isolated scratch range | HIL REQUIRED |
| FPC-T014 | 010 | Final board | Reset, brownout, retention, timing capture | No false selection/commit; timing and retention pass | HIL REQUIRED | Outputs disconnected | HIL REQUIRED |

## Execution Rules

- Target diagnostics remain read-only.
- Physical writes use only the reserved `0x0F00–0x0FFF` maintenance scratch
  area and an approved fixture.
- No test enters RUNNING, clears a real fault, or commands nonzero output.
- Physical rows remain HIL REQUIRED until actual evidence exists.
