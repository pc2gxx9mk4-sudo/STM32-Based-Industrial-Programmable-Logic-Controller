# Persistent Operating Counters Requirements

## Status

Status: IMPLEMENTED; SOFTWARE VERIFIED; PHYSICAL HIL OPEN

Module: `PersistentOperatingCounters`

Media range: F-RAM `0x0400-0x07FF`

## Problem Statement

The controller currently reports reset cause and volatile operating state, but
it cannot retain boot counts, reset-cause totals, or accumulated RUNNING time
across loss of power. The controller needs a versioned, corruption-detecting
counter store that preserves the last valid snapshot when a write is
interrupted and does not add storage traffic to safety-critical transition
paths.

## In Scope

- Persistent boot count.
- Persistent count for every `ResetCause` value.
- Last observed reset cause.
- Persistent RUNNING entry and exit counts.
- Count of boots that recovered a snapshot marked RUNNING.
- 64-bit accumulated RUNNING time in milliseconds.
- Periodic RUNNING checkpoints and transition-triggered checkpoints.
- Read-only startup recovery and cached UART diagnostics.
- Fixed-size, versioned, CRC-protected, commit-marker-last records.
- Cooperative bounded writes after output enforcement.

## Out of Scope

- Wall-clock date and time or an external real-time clock.
- Billing-grade, certified, or tamper-resistant hour metering.
- Persistent digital-output switching counts, analog statistics, or energy
  measurements.
- Persistent fault events, which are owned by `PersistentFaultHistory`.
- Automatic media repair, record erasure, destructive diagnostics, or format
  migration.
- External NOR flash or bootloader metadata.

## Functional Requirements

- **POC-FR-001:** The module shall use only F-RAM addresses
  `0x0400-0x07FF`.
- **POC-FR-002:** The range shall contain eight circular records of 128 bytes
  each.
- **POC-FR-003:** Initialization shall scan all records without writing media
  and recover the newest valid record using modulo-32-bit generation ordering.
- **POC-FR-004:** A record shall be valid only when its magic, version, length,
  reserved fields, semantic fields, CRC32, and commit marker are valid.
- **POC-FR-005:** Initialization shall add exactly one boot and exactly one
  reset-cause count in RAM, including when persistence is unavailable.
- **POC-FR-006:** A transition into RUNNING shall increment the RUN entry count
  and begin RUN time accumulation.
- **POC-FR-007:** A transition out of RUNNING shall add the complete elapsed
  interval to accumulated RUN time, increment the RUN exit count, and request
  a persistent checkpoint.
- **POC-FR-008:** While RUNNING, the module shall request a checkpoint at least
  every 10,000 ms so unexpected reset loses no more than one checkpoint
  interval plus an interrupted write.
- **POC-FR-009:** If the recovered newest record was marked RUNNING, the module
  shall increment the interrupted-RUN count for the new boot.
- **POC-FR-010:** Counter increments shall saturate instead of wrapping. The
  accumulated 64-bit RUN time shall saturate at `UINT64_MAX`.
- **POC-FR-011:** Public diagnostics shall be copied from cached RAM and shall
  not access media.
- **POC-FR-012:** State changes that occur during a write shall be coalesced
  into a subsequent snapshot; they shall not be silently lost.

## Safety Requirements

- **POC-SR-001:** Initialization and recovery shall never write F-RAM.
- **POC-SR-002:** State observation shall not request a state transition,
  clear a fault, set an output, or modify a PWM duty.
- **POC-SR-003:** RUNNING transitions shall never perform synchronous SPI
  access in the transition call path.
- **POC-SR-004:** Persistent fault-journal work shall have scheduling priority
  over operating-counter writes.
- **POC-SR-005:** A missing, unsupported, corrupt, or failed F-RAM shall not
  block the state machine, output safe-off path, CAN, RS-485, UART, or watchdog.
- **POC-SR-006:** The previous valid record shall remain recoverable until the
  replacement body has been verified and its commit marker has been written
  last.
- **POC-SR-007:** Recovery conflicts or ambiguous generation ordering shall
  disable writes and preserve diagnostic evidence.

## Timing and Resource Requirements

- **POC-TR-001:** `Process()` shall execute at most one F-RAM read or write
  operation per call.
- **POC-TR-002:** The implementation shall use `HAL_GetTick()`-compatible
  unsigned subtraction and remain correct across 32-bit tick wraparound.
- **POC-TR-003:** The module shall use no heap, blocking delays, retry loops, or
  ISR callbacks.
- **POC-TR-004:** A failed snapshot may be retried after a 1,000 ms backoff,
  with at most three consecutive failed attempts before writes are disabled
  until reset.
- **POC-TR-005:** The record buffer and all state shall be statically bounded.

## Failure Behavior

- No ready F-RAM: start RAM counters at zero, count the current boot in RAM,
  report not ready, and perform no writes.
- I/O failure during scan: report recovery failure and disable writes.
- Invalid or interrupted record: ignore it and recover an older valid record.
- Equal-generation records with different content, or half-range ambiguity:
  report conflict and disable writes.
- Write or verification failure: keep the previous committed record, retain a
  pending snapshot, apply bounded backoff, and disable writes after the third
  consecutive failed attempt.
- Saturated counter: retain the maximum representable value.

## Interfaces

- Inputs: captured `ResetCause`, observed `SystemState`, and monotonic
  millisecond tick supplied by the main loop.
- Storage: `FramDevice_Read()` and `FramDevice_Write()` only.
- Scheduling: main-loop call after `OutputControl_Process()` and
  `PwmControl_Process()`, and only when persistent fault history has no pending
  work.
- Diagnostics: cached snapshot and one read-only UART command.

## Acceptance Criteria

- Host tests prove blank-media startup, reset-cause accounting, circular
  ordering, CRC rejection, interrupted-write recovery, equal/ambiguous
  generation conflict handling, RUN accumulation, periodic checkpoints, tick
  wraparound, saturation, retry limit, and no-write initialization.
- Host tests prove no more than one media operation per `Process()` call and
  prove state changes during an active write cause a follow-up snapshot.
- `git diff --check` passes and the firmware completes a clean warning-free
  build.
- On the current board with no F-RAM fitted, UART diagnostics report not ready
  and zero media writes without changing outputs or state.
- Destructive persistence and unexpected-reset timing tests remain marked HIL
  REQUIRED until populated storage hardware is available.

## Assumptions and Open Questions

- F-RAM is an exact-identity model approved by `FramDevice` and connected to
  the existing SPI2 pin allocation; no CubeMX change is required.
- Millisecond RUN time is an operating statistic, not a calibrated real-time
  clock.
- A later product requirement may add service-maintenance reset commands, but
  automatic counter clearing is not allowed in format version 1.
- HIL must determine the practical reset-to-checkpoint loss bound and confirm
  power interruption at every write phase.
