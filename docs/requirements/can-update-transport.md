# CAN Update Transport Requirements

## Problem Statement

The update coordinator has no wire protocol. A bounded classic-CAN transport
is required to assemble an exact descriptor, stream a candidate image, and
map requests to the coordinator without changing normal control protocol 1.0
or the future bootloader range.

## Scope

### In Scope

- the wire format in `docs/protocols/can-firmware-update.md`;
- descriptor assembly and explicit little-endian decoding;
- stop-and-wait image blocks with one 256-byte page buffer;
- exact duplicate replay and conflict rejection;
- bounded response queue and non-blocking transmit retry;
- coordinator lifecycle mapping and read-only diagnostics;
- dispatcher routing without additional CAN FIFO consumers;
- exact normal-mode bxCAN filtering for control plus two update request IDs;
- host fault injection and safe internal-loopback target evidence.

### Out of Scope

- bootloader IDs `0x600` through `0x67F`;
- signature verification, anti-rollback, boot selection, or Flash programming;
- resume after reset or a sliding transfer window;
- external-CAN electrical validation without a transceiver/second node;
- automatic target tests that authorize or modify staged storage.

## Functional Requirements

| ID | Requirement |
|---|---|
| CUT-REQ-001 | Wire constants and layouts shall have one public definition source and compile-time size/ID checks. |
| CUT-REQ-002 | Only standard data frames on the three node-specific IDs with DLC 8 shall be claimed. |
| CUT-REQ-003 | Control requests shall validate version, client, token, opcode parameters, and reserved bytes before state change. |
| CUT-REQ-004 | BEGIN_DESCRIPTOR shall require cached coordinator readiness and authorization and shall reset a fixed 114-byte descriptor context without media modification. |
| CUT-REQ-005 | Descriptor blocks shall use token zero, exact sequential 24-bit indices, and zero final padding. |
| CUT-REQ-006 | OPEN shall require one complete descriptor, decode all multi-byte fields explicitly little-endian, and call coordinator Open exactly once. |
| CUT-REQ-007 | Image blocks shall require the active nonzero coordinator token and exact sequential 24-bit indices. |
| CUT-REQ-008 | Image bytes shall accumulate in one fixed 256-byte buffer and flush through coordinator Write at page/end boundaries without retaining caller frame storage. |
| CUT-REQ-009 | Nonzero final-image padding, over-length data, or an unexpected index shall not modify buffered or staged progress. |
| CUT-REQ-010 | KEEPALIVE, FINALIZE, ABORT, and GET_STATUS shall map to their coordinator/lifecycle behavior and exact stable results. |
| CUT-REQ-011 | The transport shall expose an explicit READY_TO_FINALIZE state only after all declared bytes were accepted and the last coordinator write completed. |
| CUT-REQ-012 | Exact latest control/data duplicates shall replay the exact prior response without repeating a coordinator call. |
| CUT-REQ-013 | Same sequence/index with different content shall return DUPLICATE_CONFLICT without state change. |
| CUT-REQ-014 | The response queue shall hold four frames. A full queue shall prevent request execution and increment a saturating diagnostic counter. |
| CUT-REQ-015 | Process shall attempt at most one queued transmit and perform bounded coordinator-state observation. |
| CUT-REQ-016 | In loopback, returned response frames shall be claimed as observations and shall never execute a request. |
| CUT-REQ-017 | CanDispatcher shall remain the only application caller of `CanService_TryReceive()`. |
| CUT-REQ-018 | Normal-mode hardware filters shall accept exactly normal control request, update control request, and update data request standard data IDs. |
| CUT-REQ-019 | The existing application response/telemetry IDs and control protocol 1.0 layouts shall remain unchanged. |
| CUT-REQ-020 | Cached diagnostics shall include state/result/progress, queue depth, request/duplicate/conflict/drop/transmit counters, and returned-response observations. |

## Safety and Failure Requirements

| ID | Requirement |
|---|---|
| CUT-REQ-021 | No update request shall enter RUNNING, clear a fault, request PWM, or enable an output. |
| CUT-REQ-022 | Target authorization false or coordinator not ready shall prevent descriptor/update activation and all media modification. |
| CUT-REQ-023 | Timeout, authorization loss, explicit abort, coordinator failure, or bus-off shall invalidate transport ownership and preserve an uncommitted target unless finalization already crossed its one-way boundary. |
| CUT-REQ-024 | Queue/TX failure shall never undo an accepted coordinator safety transition or cause duplicate execution. |
| CUT-REQ-025 | A successful transport FINALIZE response shall claim structural commit only, never authenticity or boot eligibility. |

## Timing and Resource Requirements

| ID | Requirement |
|---|---|
| CUT-REQ-026 | The implementation shall use fixed static state, no heap, no blocking delay, and no business logic in ISR context. |
| CUT-REQ-027 | Block arithmetic shall reject overflow and support the 520,192-byte maximum with a 24-bit block index. |
| CUT-REQ-028 | Counters shall saturate instead of wrapping. |
| CUT-REQ-029 | Stop-and-wait and BUSY responses shall keep queue and RAM use bounded independently of sender rate. |

## Acceptance Criteria

1. Protocol, requirements, design, and full test matrix precede code.
2. Host tests cover every opcode/result/layout, descriptor field, maximum
   indices, padding, duplicate, queue, TX retry, filter, lifecycle, and failure.
3. `git diff --check`, clean ARM build, and full host regression pass.
4. The identified NUCLEO reports transport ready but locked, executes no
   modifying request, retains safe outputs, and passes raw loopback.
5. External transfer/electrical/timing cases remain HIL REQUIRED.

## Assumptions and Open Questions

- Version 1.0 intentionally trades throughput for deterministic stop-and-wait
  operation. A later CAN FD product would require a new reviewed protocol.
- The host downloader CLI is a separate software module after transport wire
  behavior is frozen.
- Normal-mode filter behavior is host-tested until external CAN hardware is
  available.
