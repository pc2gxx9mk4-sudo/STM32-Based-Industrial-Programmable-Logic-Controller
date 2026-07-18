# CAN Update Transport Test Plan

## Safety Rule

Host tests use fake CAN/coordinator services. Target diagnostics remain
read-only and unauthorized. No automatic target test may open an update,
erase/program NOR, enter RUNNING, clear a fault, or request output.

## Test Matrix

| Test ID | Requirement ID | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CUT-T001 | 001-003 | Initialized transport | Wrong ID/type/DLC/version | Unclaimed wrong ID; claimed malformed update with exact result/no mutation | Host unit | Fake | NOT RUN |
| CUT-T002 | 003-004,021-022 | Coordinator unauthorized/not ready | BEGIN_DESCRIPTOR | Exact rejection; no descriptor/coordinator/media action | Host unit | Fake | NOT RUN |
| CUT-T003 | 003-005 | Authorized/ready | Valid/invalid BEGIN fields | Valid enters receiving; invalid fields exact rejection | Host unit | Fake | NOT RUN |
| CUT-T004 | 005 | Receiving descriptor | Blocks 0–28 | Exact copy/index/ACK; final zero padding; DESCRIPTOR_READY | Host unit | Fake | NOT RUN |
| CUT-T005 | 005,009 | Descriptor sequence | Skip/old/wrong-token/nonzero-final-pad | Rejected; descriptor progress unchanged | Host unit | Fake | NOT RUN |
| CUT-T006 | 006 | Complete descriptors varying each field | OPEN | Explicit LE decode; exact manifest/slot/client passed once | Host unit | Fake | NOT RUN |
| CUT-T007 | 006 | Incomplete/invalid descriptor or coordinator reject | OPEN | Exact result, no active transport session | Host unit | Fake | NOT RUN |
| CUT-T008 | 007-009,027 | Active token | First/middle/max-index/final image blocks | Exact copy, zero pad, 24-bit index, no overflow | Host unit | Fake | NOT RUN |
| CUT-T009 | 008 | 64 full blocks | Receive | One 256-byte coordinator write; source copied; enters WRITING | Host unit | Fake | NOT RUN |
| CUT-T010 | 008-009 | Non-page-multiple final image | Final block | Exact short final write, unused bytes zero required | Host unit | Fake | NOT RUN |
| CUT-T011 | 007-009 | Wrong token/index/padding/over-length or WRITING | Data frame | Exact rejection; buffer/coordinator unchanged | Host unit | Fake | NOT RUN |
| CUT-T012 | 011 | All bytes accepted; last write pending/completed | Process | WRITING then READY_TO_FINALIZE only after completion | Host unit | Fake | NOT RUN |
| CUT-T013 | 010 | Active lifecycle states | KEEPALIVE/FINALIZE/ABORT/GET_STATUS | Exact coordinator call/result/state/detail | Host unit | Fake | NOT RUN |
| CUT-T014 | 010,023-025 | Coordinator timeout/auth loss/failure/complete | Process | Token/buffers invalidated; exact terminal mapping; no false authenticity | Host unit | Fake | NOT RUN |
| CUT-T015 | 012 | Latest control/data request | Exact retransmit | Byte-identical response replay; no repeated call/copy | Host unit | Fake | NOT RUN |
| CUT-T016 | 013 | Same sequence/index | Change one byte | DUPLICATE_CONFLICT; no mutation | Host unit | Fake | NOT RUN |
| CUT-T017 | 014 | Four queued responses | Fifth request | Claimed/drop counted; no state/coordinator change | Host unit | Fake | NOT RUN |
| CUT-T018 | 014-015,024 | Queue nonempty; CAN mailbox busy/failure/success | Process | Head retained on failure, one attempt/call, FIFO order | Host unit | Fake | NOT RUN |
| CUT-T019 | 016 | Loopback response ID | Feed response/ACK | Claimed observation only; no request execution | Host unit | Fake/read-only | NOT RUN |
| CUT-T020 | 017 | Complete source | Search receive call sites | Dispatcher remains sole caller | Review | Read-only | NOT RUN |
| CUT-T021 | 018 | Normal mode config | Initialize CanService | One exact 16-bit list filter contains three data IDs and no RTR/extended | Host unit | Fake HAL | NOT RUN |
| CUT-T022 | 018 | Duplicate/invalid IDs or filter HAL failure | Initialize | Fail closed before CAN start | Host unit | Fake HAL | NOT RUN |
| CUT-T023 | 019 | Existing protocol tests | Full suite | CAN 1.0 layouts/IDs/Phase 1 seven tests preserved | Host/build | Safe | NOT RUN |
| CUT-T024 | 020,026,028-029 | Reduced maxima/source review | Repeat events | Snapshot exact, counters saturate, fixed buffers/no heap/delay | Host/review | Fake | NOT RUN |
| CUT-T025 | 001-029 | Complete tree | diff check, clean ARM build, full host suite | Warning-free and no regression | Build | No media | NOT RUN |
| CUT-T026 | 021-022 | Correct NUCLEO, unauthorized/no NOR | Flash/reset/UART `e`, raw loopback | Transport locked, zero update/media actions, safe outputs, raw pass | Target/manual | Read-only | NOT RUN |
| CUT-T027 | 001-029 | External CAN/NOR/service fixture | Full min/max transfer and retransmission | Exact bytes/timing/finalize across two nodes | HIL | Isolated load-free fixture | HIL REQUIRED |
| CUT-T028 | 023-024 | External fixture | Bus-off/timeout/power interruption in each phase | Fail closed; no invalid candidate activation | HIL | Controlled interruption | HIL REQUIRED |

## Commands

```bash
git diff --check
rg -n "CanService_TryReceive\\s*\\(" \
  firmware/Industrial_Controller/app \
  firmware/Industrial_Controller/services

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

External-CAN and physical-NOR claims remain HIL REQUIRED.
