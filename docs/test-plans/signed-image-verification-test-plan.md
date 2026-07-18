# Signed Image Verification Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| SIV-T001 | 001,002 | Frozen manifest | Build canonical message | Exact 66 bytes/LE/domain | Host unit | No key secret |
| SIV-T002 | 006,022 | Vendored 4.0.3 | Verify archive checksum/files/license | Exact provenance; unmodified files | Review/build | No hardware |
| SIV-T003 | 006 | Monocypher compiled | RFC 8032 Ed25519 vectors | Valid accepted; bit corruptions rejected | Host unit | Public vectors |
| SIV-T004 | 006,014 | OpenSSL-generated vector | Verify target wrapper | Independent signature accepted | Host unit | Ephemeral key removed |
| SIV-T005 | 025 | SHA-256 module | Empty, `abc`, long, million-`a` vectors | Exact NIST digests | Host unit | No hardware |
| SIV-T006 | 025 | SHA-256 module | Chunk sizes/boundaries 0,1,55,56,63,64,65,256 | Incremental equals one-shot | Host unit | No hardware |
| SIV-T007 | 003,004 | Trust configs | Empty, duplicates, reserved IDs, bad keys, >4 | Empty locked; invalid configs disabled | Host unit | Fail closed |
| SIV-T008 | 005,019 | Fake committed slots | Unknown algorithm/key, target mismatch, invalid slot | Reject; zero NOR reads | Host unit | Read-only |
| SIV-T009 | 006,007 | Matching key/manifest | Valid and corrupted signature | Valid enters HASHING; corrupt rejects with zero reads | Host unit | Read-only |
| SIV-T010 | 008,009 | Valid signature/image | Process complete image | One <=256-byte read/call; AUTHENTIC | Host unit | Fake NOR |
| SIV-T011 | 008,025 | Maximum image | Scan 520,192 bytes | Exact bounded completion | Host unit | Fake NOR |
| SIV-T012 | 009,019 | Signed descriptor | Corrupt image byte/CRC/SHA | REJECTED; no authenticity | Host unit | Fake NOR |
| SIV-T013 | 011,019 | Active scan | Read failure/storage not ready/manifest loss | FAILED; lease released | Host unit | Fake NOR |
| SIV-T014 | 011,020 | Active/completed scan | Cancel or restart | Prior proof cleared; lease released/reacquired | Host unit | Read-only |
| SIV-T015 | 012,013 | Staged storage | Acquire lease then prepare; modifying then acquire | Both conflicts rejected/counted | Host unit | Fake storage |
| SIV-T016 | 013,026 | Lease API | Duplicate acquire/release and counter cap | Stable rejection/saturation | Host unit | No hardware |
| SIV-T017 | 010,017 | Any state | Repeated snapshots/string conversion | Stable/read-only | Host unit | No media access |
| SIV-T018 | 014,015 | Ephemeral encrypted Ed25519 PEM | Run signer | Exact descriptor; OpenSSL verify PASS | Host/CLI unit | Temp key only |
| SIV-T019 | 014-016 | Signer inputs | Bad version/target/key, non-Ed25519 key, bad passphrase, existing output | Refused; no partial output | Host/CLI unit | Temp files only |
| SIV-T020 | 014 | Signed descriptor/image | Existing bundle then inspect | Bundle accepts; signature remains not target-verified | Host/CLI unit | No CAN traffic |
| SIV-T021 | 018 | Verifier/diagnostic | Inspect opcodes/calls and UART snapshot | No state/output/write/control effects | Review + host | Safety invariant |
| SIV-T022 | 001-027 | Feature complete | `git diff --check`, clean target, full CTest | PASS | Build/host | No hardware output |
| SIV-T023 | 004,017-019 | Correct NUCLEO, no NOR/key | Flash/reset/UART `e` | Verifier locked; zero reads/writes; outputs safe | Target/manual | Read-only diagnostic |
| SIV-T024 | 024,027 | Same target with host vector build | Time Ed25519 and stack high-water | Within reviewed watchdog/stack budget | HIL REQUIRED | Instrumented non-production build |
| SIV-T025 | 008-012,021 | Fitted NOR + provisioned test public key | Scan signed image; tamper/reset/power interruption | Correct authentic/reject/fail behavior | HIL REQUIRED | Outputs isolated |

## Execution Rules

- SIV-T001 through SIV-T023 are required before feature integration when the
  existing NUCLEO is uniquely identified.
- Ephemeral host test private keys are created only in temporary directories,
  permission-restricted, and deleted by the test harness.
- SIV-T024 and SIV-T025 remain `HIL REQUIRED` until instrumentation and fitted
  NOR/test-key hardware are available.
- An AUTHENTIC result must never be relabeled BOOTABLE before anti-rollback and
  boot-policy acceptance.

## Execution Status — 2026-07-18

| Tests | Status | Evidence |
|---|---|---|
| SIV-T001–T021 | PASS | Warning-as-error host build and 29/29 CTest executables; focused SHA-256 and verifier tests; 30 Python signer/bundle/client cases |
| SIV-T022 | PASS | `git diff --check`, warning-free clean ARM build, 168,544-byte Flash / 11,256-byte RAM |
| SIV-T023 | PASS | Uniquely identified STM32F446RE flashed/verified; UART showed zero trusted keys, zero verifier reads, FAULT-safe PWM/output state |
| SIV-T024 | HIL REQUIRED | Instrumented Ed25519 execution-time and stack high-water measurement was not run |
| SIV-T025 | HIL REQUIRED | No fitted NOR, provisioned test public key, or controlled power-interruption fixture |

Detailed commands and unedited relevant UART fields are recorded in
`docs/test-results/signed-image-verification-2026-07-18.md`.
