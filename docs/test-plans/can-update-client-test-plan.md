# CAN Update Host Client Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| CUC-T001 | 001,002 | Constants loaded | Compare IDs/layout values to frozen protocol | Exact values | Host unit | No hardware |
| CUC-T002 | 002,003 | Valid descriptor/image | Create and parse bundle | Byte-exact round trip | Host unit | No hardware |
| CUC-T003 | 002,004 | Valid bundle | Corrupt each header field and payload CRC | Each rejected | Host unit | No hardware |
| CUC-T004 | 002,004 | Valid bundle | Truncate at every boundary and append bytes | Each rejected | Host unit | No hardware |
| CUC-T005 | 003,004 | Descriptor variants | Wrong length/CRC/SHA, zero IDs/signature, oversize | Rejected before write | Host unit | No hardware |
| CUC-T006 | 004,013 | Valid bundle | Inspect as JSON/text | Exact metadata; signature unverified | Host unit | No trust claim |
| CUC-T007 | 005-007 | Fake authorized target | Transfer short image | Exact request order/layout; COMPLETE | Host unit | No hardware |
| CUC-T008 | 005,007,025 | Valid boundary images | Final partial blocks and maximum indices | Zero padding and U24 indices exact | Host unit | No hardware |
| CUC-T009 | 006,008 | Fake target | Check all control correlations/tokens | Only matching response advances | Host unit | No hardware |
| CUC-T010 | 007,008 | Fake target | Wrong ACK low byte/next index/token | Fail closed or ignore stale frame as specified | Host unit | No hardware |
| CUC-T011 | 008,012 | Fake target | Malformed expected-ID response fields | Transfer fails | Host unit | No hardware |
| CUC-T012 | 009 | Fake target drops first response | Client times out | Identical request retransmitted; one advance | Host unit | No hardware |
| CUC-T013 | 009,022 | Fake target drops all responses | Exhaust retries | Bounded failure | Host unit | No hardware |
| CUC-T014 | 010,011 | Fake target remains busy temporarily | Poll PREPARING/WRITING | Bounded polls and keepalive; resumes | Host unit | No hardware |
| CUC-T015 | 010,012,023 | Fake target never leaves busy | Reach deadline | Bounded failure and abort | Host unit | No hardware |
| CUC-T016 | 009,020 | Active fake session | Adapter error or KeyboardInterrupt | One best-effort ABORT; adapter closed | Host/CLI unit | No hardware |
| CUC-T017 | 012,019 | Fake target | Each terminal non-OK result and FAILED state | Nonzero failure; no bypass | Host unit | No hardware |
| CUC-T018 | 014 | Existing output | Bundle without/with `--force` | Refuse, then atomic replace | Host/CLI unit | Temp files only |
| CUC-T019 | 015,018 | CLI | Transfer without acknowledgement/bad timing | Reject before adapter import/open | Host/CLI unit | No CAN traffic |
| CUC-T020 | 016 | `python-can` absent | Request transfer adapter | Clear installation error | Host/CLI unit | No CAN traffic |
| CUC-T021 | 017,021 | All commands | Inspect sent opcodes/accepted args/logs | No control/output/boot/private-key surface | Review + host unit | Safety invariant |
| CUC-T022 | 001-025 | Feature complete | Run `git diff --check` and full CTest | PASS | Build/host | No hardware |
| CUC-T023 | Regression | Feature complete | Clean ARM CMake/Ninja build | Warning-free PASS | Build | Firmware unchanged |
| CUC-T024 | 005-015 | External transceiver, authorized storage, second node | Transfer a signed test candidate | Structural COMPLETE with captured trace | HIL REQUIRED | Maintenance setup; outputs isolated |
| CUC-T025 | 009-012 | Same HIL | Inject loss, stale frames, bus-off, reset, authorization loss | Bounded safe failure/recovery | HIL REQUIRED | No production load |

## Execution Rules

- CUC-T001 through CUC-T023 are required before feature integration.
- Tests use generated temporary data and fake adapters; no private key is used.
- CUC-T024 and CUC-T025 remain `HIL REQUIRED` until the custom external-CAN
  and storage hardware exists. They must not be marked PASS from loopback.
- This host-only module does not require flashing the unchanged target image.

## Execution Status — 2026-07-18

- CUC-T001 through CUC-T023: **PASS** on `feature/can-update-client` at
  `05991a6`; see `docs/test-results/can-update-client-2026-07-18.md`.
- CUC-T024: **HIL REQUIRED** — no external CAN interface, fitted NOR, or
  authorized target is available.
- CUC-T025: **HIL REQUIRED** — physical fault injection requires the same
  controlled two-node setup.

