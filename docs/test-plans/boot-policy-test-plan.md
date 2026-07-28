# Boot Metadata and Rollback Policy Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| BPR-T001 | 001–003 | Known metadata | Encode/decode | Exact 128 bytes and all LE offsets | Host unit | Fake F-RAM |
| BPR-T002 | 004,021 | Erased media | Initialize | Ready, NOT_FOUND, zero writes | Host unit | Read-only |
| BPR-T003 | 004,005 | Valid journal | Generations normal/wrap | Unique newest selected | Host unit | Fake F-RAM |
| BPR-T004 | 005,021 | Crafted records | Equal-different or half-range | Conflict; not ready | Host unit | Fail closed |
| BPR-T005 | 004,023 | One field changed | Corrupt magic/version/length/reserved/state/flags/identity/CRC/commit | Record rejected by exact class | Host unit | No target writes |
| BPR-T006 | 006,024 | Prior valid record | Interrupt after every write-byte prefix | Prior or complete new record recovered | Host unit | Exhaustive fault injection |
| BPR-T007 | 006,026 | Store active | Fail invalidate/body/readback/commit/final-read | Store fails; cache unchanged | Host unit | Fake F-RAM |
| BPR-T008 | 007 | Sentinel outputs | Invalid load/store args/failures | Outputs unchanged | Host unit | No hardware |
| BPR-T009 | 008,023 | Identity variants | Boundary length, product/version zero, uniform digest | Only valid identity accepted | Host unit | Pure policy |
| BPR-T010 | 009,011,022 | CONFIRMED | Older/equal/newer/product mismatch | Only exact newer product accepted and bound | Host unit | No media |
| BPR-T011 | 010 | Valid/invalid identity | Create factory confirmed | Exact CONFIRMED or refusal | Host unit | No automatic seed |
| BPR-T012 | 012 | INSTALL_PENDING | Recovery false/true transition | Only explicit verified transition enters INSTALLING | Host unit | No NOR operation |
| BPR-T013 | 013 | INSTALLING | Matching/mismatching installed identity | Exact match enters TRIAL attempts=0 | Host unit | No Flash operation |
| BPR-T014 | 014 | TRIAL attempts 0..3 | Prepare boot repeatedly | Three durable trials then rollback action | Host unit | No jump |
| BPR-T015 | 015,025 | TRIAL | Exact/mismatched confirmation | Exact promotes; mismatch unchanged | Host unit | No RUN/output |
| BPR-T016 | 016 | ROLLBACK_PENDING | Exact/mismatched restored identity | Exact returns to prior confirmed floor | Host unit | No copy |
| BPR-T017 | 017 | Every state | Require recovery | RECOVERY_REQUIRED; recovery action only | Host unit | Fail closed |
| BPR-T018 | 018 | Sentinel input/output | Every successful/failed transition | Input unchanged; failed output unchanged | Host unit | Pure functions |
| BPR-T019 | 019 | Counter cap test build | Repeat failures/stores | Counters saturate | Host unit | No wrap |
| BPR-T020 | 020,021 | Current app code | Search callers/commands | Init/snapshot only; no mutation/reset/jump | Review + host | Diagnostic only |
| BPR-T021 | 003 | Existing F-RAM modules | Address-boundary instrumentation | No access outside `0x0800–0x0BFF` | Host unit | Protects prior data |
| BPR-T022 | 029,030 | Max scan/store | Count fake transfers/bytes | <=8×128 init reads; <=260 store bytes | Host unit | Bounded |
| BPR-T023 | 001–032 | Feature complete | `git diff --check`, clean target, full CTest | PASS | Build/host | No output command |
| BPR-T024 | 020,021 | Correct NUCLEO, no F-RAM | Flash/reset/UART `e` | Store not ready, zero writes, outputs safe | Target/manual | Read-only |
| BPR-T025 | 024,027 | Fitted F-RAM/NOR and bootloader | Power interruption at each real transition | Prior/new state recovered; safe recovery | HIL REQUIRED | Outputs isolated |
| BPR-T026 | 012–017,027 | Relocated signed images | Install/crash/three trials/confirm/rollback/tamper | Exact state/action and recovery | HIL REQUIRED | Bootloader required |
| BPR-T027 | 009,018,033 | Existing valid record | Try arbitrary factory/lower/skipped/altered successor | Store rejects; cache/media authority unchanged | Host unit | Anti-rollback boundary |

## Execution Rules

- Host tests shall compile project code with warnings as errors and no target
  HAL dependency other than fake F-RAM functions.
- The exhaustive write-prefix test shall include stale valid data in the target
  slot; clearing the commit before body overwrite is mandatory.
- Tests shall compare entire identities and metadata, not only state enums.
- The target diagnostic shall not seed metadata, request installation, reset,
  enter RUNNING, clear a fault, or set a nonzero output.
- BPR-T025 and BPR-T026 remain HIL REQUIRED until fitted memories, a relocated
  application, and the immutable bootloader exist.

## Execution Status — 2026-07-18

- BPR-T001–T023 and BPR-T027: PASS in warning-as-error host tests, full
  32/32 CTest regression, review, and clean ARM build.
- BPR-T024: PASS on uniquely identified NUCLEO-F446RE. UART reported absent
  F-RAM, metadata `NOT_READY`, zero metadata I/O, and safe outputs.
- BPR-T025–T026: HIL REQUIRED. External F-RAM/NOR and the immutable
  bootloader/relocated application are not present.
- Complete commands and actual output are recorded in
  `docs/test-results/boot-policy-2026-07-18.md`.
