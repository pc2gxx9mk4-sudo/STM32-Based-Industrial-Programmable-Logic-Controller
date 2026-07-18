# Signed Image Verification Requirements

## Problem Statement

Committed staged manifests are only structurally valid. The controller needs a
fail-closed, bounded mechanism that authenticates signed metadata and rescans
the exact staged image before later boot policy can consider it.

## Scope

### In Scope

- signed-image policy 1.0 and exact canonical message;
- Ed25519 verification against a fixed public-key trust store;
- incremental SHA-256 and CRC32 rescan of a committed NOR image;
- exclusive staged-slot read lease during verification;
- cooperative verifier lifecycle, cached diagnostics, and UART status;
- host-side descriptor signing through OpenSSL 3.x;
- upstream cryptographic source provenance and fixed vectors.

### Out of Scope

- committing or generating a production private key;
- anti-rollback/version-floor decisions;
- boot selection, internal-Flash erase/program, confirmation, or rollback;
- persistent authentication cache;
- accepting a staged candidate without a full rescan;
- asserting production security certification.

## Functional Requirements

| ID | Requirement |
|---|---|
| SIV-REQ-001 | Algorithm IDs, key IDs, canonical message, and hash/CRC definitions shall match `docs/protocols/signed-image.md`. |
| SIV-REQ-002 | Canonical serialization shall be explicit and little-endian, with compile-time size checks and no packed-structure casts. |
| SIV-REQ-003 | The trust store shall hold at most four immutable Ed25519 public keys and reject duplicate/invalid IDs, unsupported algorithms, and zero/all-`0xFF` keys. |
| SIV-REQ-004 | The checked-in target configuration shall contain no private key and zero trusted production keys, causing authentication requests to fail closed until provisioning. |
| SIV-REQ-005 | Start shall accept only one committed manifest-valid slot, supported algorithm, matching trusted key, matching nonzero product target ID, valid image range, idle staged storage, and acquired read lease. |
| SIV-REQ-006 | Signature verification shall use Monocypher 4.0.3 `crypto_ed25519_check()` on the exact 66-byte canonical message. |
| SIV-REQ-007 | Signature failure shall terminate before reading any candidate image byte. |
| SIV-REQ-008 | After signature success, Process shall read at most one 256-byte NOR chunk per call and update SHA-256, CRC32, offset, and saturating diagnostics. |
| SIV-REQ-009 | Completion shall require exact image length, CRC32 equality, and constant-size SHA-256 equality against the signed descriptor. |
| SIV-REQ-010 | Success shall identify the verified slot/generation/version/target/key/digests in a cached snapshot, while explicitly not claiming boot eligibility. |
| SIV-REQ-011 | Cancel, read failure, storage invalidation, or internal error shall release the read lease and retain a stable failure result. |
| SIV-REQ-012 | Staged-image preparation shall be rejected while any verifier read lease is active; lease acquisition shall be rejected during modifying storage work. |
| SIV-REQ-013 | Read-lease acquisition/release and range queries shall be bounded, non-recursive, and diagnostic-counted. |
| SIV-REQ-014 | The host signer shall compute image CRC32/SHA-256, build descriptor bytes 0–49, sign the exact canonical message with OpenSSL Ed25519, verify the produced signature with the derived public key, and write exactly 114 descriptor bytes atomically. |
| SIV-REQ-015 | The signer shall accept encrypted PEM keys through an environment-variable passphrase reference and shall never print or copy private-key material. |
| SIV-REQ-016 | Bundle inspection shall report the signed-image algorithm/key and continue to state that host structural inspection is not target trust verification. |
| SIV-REQ-017 | The module shall expose stable English state/result strings and a read-only diagnostic snapshot. |

## Safety and Failure Requirements

| ID | Requirement |
|---|---|
| SIV-REQ-018 | Authentication shall never enter RUNNING, clear faults, enable outputs, change PWM, modify CAN ownership, or write NOR/FRAM/internal Flash. |
| SIV-REQ-019 | Unknown key, unsupported algorithm, target mismatch, bad signature, hash mismatch, CRC mismatch, or media failure shall fail closed. |
| SIV-REQ-020 | A previous successful volatile snapshot shall be invalidated when a new verification starts or is cancelled; it shall never be persisted as proof for another boot. |
| SIV-REQ-021 | Bootloader policy shall be required to rescan and reauthenticate before internal-Flash programming, regardless of an application snapshot. |
| SIV-REQ-022 | Cryptographic upstream version, archive checksum, license, source files, and local modifications shall be recorded. |

## Timing and Resource Requirements

| ID | Requirement |
|---|---|
| SIV-REQ-023 | No heap, blocking delay, ISR cryptography, or unbounded loop is permitted. |
| SIV-REQ-024 | One Process call may perform one bounded Ed25519 verification or one bounded 256-byte read/hash step; target execution time shall later be measured. |
| SIV-REQ-025 | SHA-256 shall support incremental input through at least the 520,192-byte slot limit and correct final padding across 32-bit tick-independent execution. |
| SIV-REQ-026 | Counters shall saturate rather than wrap. |
| SIV-REQ-027 | Added target Flash/RAM and stack use shall be measured against the STM32F446RET6 budget. |

## Interfaces

- `StagedImageStorage`: committed manifest, image range, read lease.
- `NorFlashDevice`: bounded read-only 1–256-byte transfers.
- `SignedImageVerifier`: trust configuration, Start/Cancel/Process/snapshot.
- `CommandHandler`: cached status only; no diagnostic auto-start.
- Host CLI: `sign-descriptor`, then existing `bundle`/`inspect`/`transfer`.

## Acceptance Criteria

1. Protocol, requirements, design, and complete test matrix precede code.
2. Official Monocypher archive checksum matches before unmodified files are
   vendored; upstream vectors and independent OpenSSL-generated vectors pass.
3. SHA-256 NIST vectors, canonical serialization, key-policy, lease, every
   corruption/failure, full maximum image scan, and signer CLI are host-tested.
4. `git diff --check`, full host CTest, and warning-free clean ARM build pass.
5. With no provisioned key/NOR, target boot remains locked, performs no media
   writes or verification read, and keeps outputs safe.
6. Physical NOR scan timing and tamper tests remain HIL REQUIRED.

## Assumptions and Open Questions

- Public-key provisioning is intentionally a build-time release action.
- Version-floor and key-revocation lifecycle are frozen in the next boot-policy
  module; signature verification alone does not prevent rollback.
- A later secure element may protect signing operations, but the controller
  needs only public keys and does not require one to verify Ed25519.

