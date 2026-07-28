# CAN Update Host Client Requirements

## Problem Statement

The application-staging protocol has no reproducible host-side implementation.
Operators need a deterministic tool that validates an update bundle, performs
the exact stop-and-wait CAN 1.0 exchange, retries without duplicate execution,
and fails without making authenticity or bootability claims.

## Scope

### In Scope

- a versioned offline bundle containing one 114-byte descriptor and its image;
- strict bundle and descriptor validation before CAN traffic;
- bundle assembly from an externally generated descriptor and image;
- human-readable and JSON bundle inspection;
- a transport-independent stop-and-wait update client;
- an optional `python-can` adapter for real CAN interfaces;
- bounded timeout, retry, polling, keepalive, and best-effort abort behavior;
- deterministic fake-bus host tests and command-line error handling.

### Out of Scope

- private-key storage or signature creation;
- cryptographic signature verification or target trust decisions;
- target maintenance-authorization control;
- automatic target-slot selection;
- bootloader communication or internal-Flash programming;
- claiming external CAN validation without a transceiver and second node.

## Functional Requirements

| ID | Requirement |
|---|---|
| CUC-REQ-001 | Wire constants shall match `docs/protocols/can-firmware-update.md` without importing target compiler artifacts. |
| CUC-REQ-002 | The bundle format shall be explicitly little-endian, versioned, exact-length, and protected by a CRC32 over descriptor plus image. |
| CUC-REQ-003 | Bundle creation shall accept exactly one 114-byte externally generated descriptor and one image, then verify declared length, image CRC32, and SHA-256 before writing output. |
| CUC-REQ-004 | Descriptor parsing shall reject zero signature algorithm/key ID, zero firmware version/target ID, invalid image length, a zero signature field, and trailing or truncated input. It shall not claim that the signature is authentic. |
| CUC-REQ-005 | The client shall issue BEGIN_DESCRIPTOR, 29 descriptor blocks, OPEN, sequential image blocks, FINALIZE, and state polling in the frozen order. |
| CUC-REQ-006 | Control frames shall use a nonzero client ID, modulo-256 sequence values, and the token returned by OPEN for session operations. |
| CUC-REQ-007 | Data blocks shall use a 24-bit little-endian index, four payload bytes, zero final padding, and wait for a matching ACK before advancing. |
| CUC-REQ-008 | A response shall be accepted only when ID, standard/data-frame form, DLC, version, opcode, correlation fields, result, token, and next-block fields are valid for the outstanding request. |
| CUC-REQ-009 | A timeout shall retransmit the byte-identical outstanding frame with the same sequence/index. Retry exhaustion shall fail and attempt one bounded best-effort ABORT when a session token exists. |
| CUC-REQ-010 | BUSY during media work shall be handled by bounded status polling with configurable poll interval and overall operation deadline. |
| CUC-REQ-011 | The client shall send KEEPALIVE before the target's 5,000 ms default inactivity timeout when a pre-finalize operation remains busy. |
| CUC-REQ-012 | Terminal target results, FAILED state, malformed response, wrong token, backward/forward ACK, and operation deadline shall produce a nonzero CLI exit. |
| CUC-REQ-013 | COMPLETE shall be reported as a structurally committed staged image only, not as verified, selected, booted, or confirmed firmware. |
| CUC-REQ-014 | The CLI shall provide `bundle`, `inspect`, and `transfer` commands and shall never overwrite an existing bundle unless explicitly requested. |
| CUC-REQ-015 | Real transfer shall require an explicit node ID, slot, interface, channel, and acknowledgement that target maintenance authorization is physically established. |
| CUC-REQ-016 | The core client and bundle parser shall use only the Python standard library; real CAN support may use an optional `python-can` dependency with a clear missing-dependency error. |

## Safety and Failure Requirements

| ID | Requirement |
|---|---|
| CUC-REQ-017 | The host tool shall not issue RUN, CLEAR_FAULT, PWM, output, boot-selection, or reset commands. |
| CUC-REQ-018 | Validation failure shall occur before the CAN adapter is opened. |
| CUC-REQ-019 | The tool shall not attempt to bypass target UNAUTHORIZED, NOT_READY, STORAGE_FAILURE, or INVALID_SESSION results. |
| CUC-REQ-020 | Ctrl-C and ordinary exceptions after OPEN shall trigger at most one bounded best-effort ABORT and then release the CAN adapter. |
| CUC-REQ-021 | Logs shall not contain private keys; this module never accepts a private-key argument. |

## Timing and Resource Requirements

| ID | Requirement |
|---|---|
| CUC-REQ-022 | Response timeout, retry count, poll interval, and total deadline shall have validated finite ranges. |
| CUC-REQ-023 | No unbounded receive or polling loop is permitted. |
| CUC-REQ-024 | Progress reporting shall be rate-bounded and shall not affect protocol timing. |
| CUC-REQ-025 | Images larger than 520,192 bytes or requiring an out-of-range 24-bit block index shall be rejected offline. |

## Interfaces

- Input files: descriptor, raw firmware image, or version-1 update bundle.
- CAN adapter: minimal `send(frame)` and `receive(timeout)` interface.
- Optional runtime adapter: `python-can` 4.x compatible bus.
- Output: bundle file, inspection JSON/text, progress, and process exit status.

## Acceptance Criteria

1. Requirements, design, bundle format, and complete test matrix precede code.
2. Standard-library host tests cover format, validation, every protocol phase,
   retries, duplicate responses, malformed responses, busy polling, abort, and
   CLI behavior.
3. The tests are part of the existing host CTest regression.
4. `git diff --check`, all host tests, and the clean ARM target build pass.
5. No target flash or CubeMX change is required for this host-only module.
6. Real external transfer remains HIL REQUIRED until authorized target storage
   and an external CAN interface are available.

## Assumptions and Open Questions

- The current target is intentionally unauthorized, so target-side staging
  must not be exercised automatically.
- The future signing tool will generate the 114-byte descriptor consumed here.
- Slot selection remains an explicit operator decision until a read-only slot
  inventory protocol is reviewed.
