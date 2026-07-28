# Firmware Update Coordinator Test Plan

## Scope and Safety Rule

All modifying lifecycle tests use a fake staged-storage service. Target tests
are read-only and shall observe permanently false authorization. Status terms
are `PASS`, `FAIL`, `BLOCKED`, `NOT RUN`, and `HIL REQUIRED`.

## Test Matrix

| Test ID | Requirement ID | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FUC-T001 | 001 | Null callback and timeout below/above bounds | Initialize each | Rejected and DISABLED | Host unit | Fake/read-only | PASS |
| FUC-T002 | 001-002,014 | Valid config, fake storage ready/idle | Initialize/read snapshot | IDLE, configured fields exact, no media command | Host unit | Fake/read-only | PASS |
| FUC-T003 | 003,016-017 | Authorization false | Open valid candidate | UNAUTHORIZED, no token, no prepare | Host unit | Fake | PASS |
| FUC-T004 | 003 | Invalid client/slot/null token/not-ready/busy/conflict | Open each | Exact rejection, no session or modifying call | Host unit | Fake | PASS |
| FUC-T005 | 003-004 | Authorized valid open | Open | One prepare, nonzero token, PREPARING, owner/progress exact | Host unit | Fake | PASS |
| FUC-T006 | 004,019 | Repeated open/abort cycles across token wrap | Open cycles | Token never zero; no authentication claim | Host unit | Fake | PASS |
| FUC-T007 | 005-006 | Active owner | Wrong client/token keepalive/write/finalize/abort | INVALID_SESSION; activity and storage unchanged | Host unit | Fake | PASS |
| FUC-T008 | 006,021 | Active owner near tick wrap | Keepalive before/after wrap | Accepted and wrap-safe activity refreshed | Host unit | Fake | PASS |
| FUC-T009 | 007 | Preparing then staged ready | Process | READY_FOR_DATA with cached progress | Host unit | Fake | PASS |
| FUC-T010 | 006-007 | Ready session | Valid sequential/page-bounded write | One copied staged write, WRITING, activity refreshed | Host unit | Fake | PASS |
| FUC-T011 | 006-007 | Active session | Null/zero/oversize/out-of-order/busy writes | Rejected; activity not refreshed | Host unit | Fake | PASS |
| FUC-T012 | 007,012 | Write active then success/failure | Process snapshots | Success returns ready; failure terminal and owner invalid | Host unit | Fake | PASS |
| FUC-T013 | 008 | Partial versus fully durable image | Finalize | Partial rejected; complete accepted exactly once | Host unit | Fake | PASS |
| FUC-T014 | 008,011-012 | Finalizing | Process success/CRC/media failure | COMPLETE or exact FAILED result; owner invalid | Host unit | Fake | PASS |
| FUC-T015 | 009 | Preparing/ready/writing | Explicit abort | Owner invalid immediately; staged abort once; IDLE after completion | Host unit | Fake | PASS |
| FUC-T016 | 009,011 | Finalize accepted | Abort | Rejected; commit lifecycle continues | Host unit | Fake | PASS |
| FUC-T017 | 006,010,021 | Active before finalize, including tick wrap | Advance past timeout | TIMEOUT, token invalid immediately, cooperative abort | Host unit | Fake | PASS |
| FUC-T018 | 010,016 | Active before finalize | Revoke authorization | AUTHORIZATION_LOST and cooperative abort | Host unit | Fake | PASS |
| FUC-T019 | 011 | Finalizing past timeout/revocation | Process | No abort; bounded finalize completes/fails from storage | Host unit | Fake | PASS |
| FUC-T020 | 012-013 | COMPLETE/FAILED and staged ready/idle | Open next candidate | Valid new session accepted; prior terminal result replaced | Host unit | Fake | PASS |
| FUC-T021 | 014-015,023 | Reduced counter maximum/source review | Repeat rejects/events | Counters saturate; no heap/delay/unbounded loop | Host unit/review | Fake | PASS |
| FUC-T022 | 018,020 | Diagnostic snapshot | Read repeatedly | No policy callback/media command/state/output effect | Host unit | Fake/read-only | PASS |
| FUC-T023 | 001-023 | Complete tree | `git diff --check`, clean ARM build, full host suite | Warning-free and no regression | Build | No media | PASS |
| FUC-T024 | 017-018 | Correct NUCLEO, no NOR/service input | Flash/reset/UART `e` | Update locked/unavailable, zero modifying commands, outputs safe | Target/manual | Read-only | PASS |
| FUC-T025 | 003-023 | Approved NOR and physical service input | Full authorized candidate lifecycle | Policy, timing, abort, commit, and outputs match design | HIL | Isolated fixture | HIL REQUIRED |

## Commands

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

Target execution is permitted only after unique board identification. It is
read-only until a reviewed service input, NOR fixture, and safe-output HIL
procedure exist.

Execution evidence for the PASS rows is recorded in
`docs/test-results/firmware-update-coordinator-2026-07-18.md`.
