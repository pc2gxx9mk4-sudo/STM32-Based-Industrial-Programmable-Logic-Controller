# Firmware Update Coordinator Requirements

## Problem Statement

The staged-image storage layer can prepare, write, and commit a candidate, but
it intentionally has no maintenance authorization, client ownership, session
timeout, or transport-independent update lifecycle. A coordinator is required
before a CAN, UART, or bootloader transfer protocol can safely call that layer.

## Scope

### In Scope

- physical-maintenance authorization through an injected policy callback;
- one exclusive update session identified by client ID and nonzero token;
- cooperative prepare, sequential image write, finalize, abort, and timeout;
- fail-closed behavior on authorization loss or storage failure;
- cached diagnostics and saturating counters;
- current-target integration with update authorization permanently false;
- host fault injection and lifecycle tests.

### Out of Scope

- CAN or UART wire framing and host download tools;
- use of the bootloader-reserved CAN range `0x600` through `0x67F`;
- cryptographic hash/signature verification or key storage;
- anti-rollback policy, boot selection, internal-Flash programming,
  confirmation, or rollback;
- automatic target diagnostics that erase or program external NOR;
- CubeMX GPIO changes or selection of the future service/boot-button pin.

## Functional Requirements

| ID | Requirement |
|---|---|
| FUC-REQ-001 | The module shall initialize only with a non-null authorization callback and an inactivity timeout from 1,000 through 60,000 ms. |
| FUC-REQ-002 | The module shall obtain staged-storage state only through its public API and shall not access NOR or SPI directly. |
| FUC-REQ-003 | Opening a session shall require current authorization, ready/idle staged storage, a nonzero client ID, a valid slot, and a structurally valid caller manifest accepted by staged storage. |
| FUC-REQ-004 | A successful open shall allocate a nonzero eight-bit token and immediately begin cooperative target-slot preparation. |
| FUC-REQ-005 | At most one session shall be active. A different client or token shall not keep alive, write, finalize, or abort that session. |
| FUC-REQ-006 | Keepalive and accepted image writes shall refresh the inactivity timestamp. Rejected operations shall not refresh it. |
| FUC-REQ-007 | Image writes shall require the staged layer to be ready for data and shall preserve its sequential-offset, length, page-boundary, copied-buffer, and CRC behavior. |
| FUC-REQ-008 | Finalize shall be accepted only after the declared image length is durably written and shall delegate CRC and commit-last validation to staged storage. |
| FUC-REQ-009 | Explicit abort shall invalidate ownership immediately and cooperatively abandon the target without writing a commit marker. |
| FUC-REQ-010 | Before finalize starts, inactivity timeout or authorization loss shall invalidate ownership and request cooperative abort. |
| FUC-REQ-011 | Once finalize is accepted, the module shall allow the bounded commit-last operation to complete and shall not treat a later session timeout as authority to interrupt the commit. |
| FUC-REQ-012 | A staged-storage failure shall make the coordinator fail closed, invalidate ownership, and retain a diagnosable terminal result. |
| FUC-REQ-013 | A new session may replace a prior COMPLETE result only when staged storage is again idle and all open preconditions pass. |
| FUC-REQ-014 | The module shall provide a cached snapshot and stable English strings without performing media access. |
| FUC-REQ-015 | Historical counters shall saturate instead of wrapping. |

## Safety Requirements

| ID | Requirement |
|---|---|
| FUC-REQ-016 | The target policy callback shall authorize update only when physical maintenance intent and the future safe-state policy are both satisfied. |
| FUC-REQ-017 | Until a dedicated service/boot input is configured and reviewed, the production target adapter shall always return unauthorized. |
| FUC-REQ-018 | Coordinator diagnostics shall be read-only and shall never enter RUNNING, clear a fault, request nonzero PWM, enable a digital output, or erase/program media. |
| FUC-REQ-019 | An update session token is coordination state, not authentication, and shall never be described as cryptographic protection. |
| FUC-REQ-020 | A structurally committed staged manifest shall not be described as authentic, bootable, or rollback-approved. |

## Timing and Resource Requirements

| ID | Requirement |
|---|---|
| FUC-REQ-021 | Time comparisons shall use unsigned subtraction and remain correct across `HAL_GetTick()` wraparound. |
| FUC-REQ-022 | One Process call shall perform bounded state observation and at most one staged-storage control request; the existing persistence scheduler remains the only owner that advances staged/NOR work. |
| FUC-REQ-023 | The module shall use fixed static state, no heap, no blocking delay, and no ISR business logic. |

## Interfaces

- Caller/transport to coordinator: open, keepalive, write, finalize, abort,
  process, ready query, and cached snapshot.
- Coordinator to staged storage: `GetSnapshot`, `StartPrepare`, `StartWrite`,
  `StartFinalize`, and `RequestAbort`.
- Target integration to coordinator: injected read-only authorization callback.

## Failure Behavior

- Invalid caller data: reject without changing the active session.
- Busy or out-of-order storage: reject without refreshing activity.
- Authorization revoked or timeout: invalidate token immediately, request
  cooperative abort, and retain the cause.
- Media/CRC/recovery failure: terminal FAILED state and no automatic retry.
- No NOR on the current NUCLEO: coordinator remains unavailable and performs no
  modifying command.

## Acceptance Criteria

1. Requirements, design, and the complete matrix exist before implementation.
2. Host tests cover authorization, ownership, lifecycle, timeout wrap, abort,
   finalization, failures, invalid inputs, and counter saturation.
3. `git diff --check`, clean ARM build, and the complete host suite pass.
4. On the uniquely identified NUCLEO without NOR/service input, UART reports
   the update path locked with zero modifying operations and outputs remain
   safe.
5. No bootloader CAN identifier or normal CAN 1.0 layout changes.

## Assumptions and Open Questions

- The future board provides a dedicated, debounced, normally inactive
  service/boot input; its pin is not yet selected.
- The future authorization policy may permit STANDBY and selected FAULT
  recovery conditions, but never RUNNING. That policy is frozen only after
  the service-input module and PCB safety review.
- Transport framing, signed-image verification, and boot policy are separate
  modules and must pass their own review gates.
