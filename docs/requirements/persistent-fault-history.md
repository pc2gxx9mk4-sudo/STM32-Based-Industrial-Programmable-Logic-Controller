# Persistent Fault History Requirements

## Document Status

Status: IMPLEMENTED; SOFTWARE VERIFIED; PHYSICAL HIL OPEN

Target: STM32F446RET6 cooperative main loop

Media: approved 32 KiB SPI F-RAM through the existing `FramDevice`

Allocated range: `0x1000-0x7FFF` (28 KiB)

## Problem Statement

The existing `FaultHistory` retains only 16 activation/clear records in RAM
and loses them at reset. Industrial diagnostics need a power-loss-tolerant,
ordered audit trail without placing SPI latency or storage failure in the
critical fault-transition path.

## In Scope

- Preserve the existing 16-record RAM history and its public behavior.
- Queue accepted RAM fault records for deferred persistence.
- Recover a fixed-record circular F-RAM journal at boot.
- Assign persistent sequence and event-bearing boot-session identifiers.
- Use explicit little-endian serialization, CRC32, and commit-last writes.
- Process persistence through a bounded cooperative state machine.
- Backfill records raised before the F-RAM journal finishes initialization.
- Publish cached, read-only diagnostics and newest-record information.
- Provide comprehensive host recovery/fault-injection coverage.

## Out of Scope

- Applying configuration values to runtime modules.
- Persistent operating counters in `0x0400-0x07FF` and reserved
  reset/storage-health metadata in `0x0800-0x0EFF`.
- SPI NOR, staged firmware, bootloader, or recovery images.
- Absolute wall-clock timestamps or RTC integration.
- Automatic CAN or Modbus replay of historical records after boot.
- Remote journal erase, normal UART erase, or destructive compaction.
- Exporting all 896 records through the current CAN 1.0 wire protocol.
- Claiming physical F-RAM operation without fitted hardware.

## Functional Requirements

### PFH-FR-001 — Existing RAM behavior

`FaultHistory` shall retain its 16-record chronological RAM ring, per-boot RAM
sequence numbers, getters, and clear behavior. Existing UART and CAN telemetry
consumers shall remain compatible.

### PFH-FR-002 — Deferred notification

After a record is accepted into RAM, `FaultHistory_RecordEvent()` shall submit
a bounded copy to `PersistentFaultHistory`. Submission shall not access SPI,
wait for media, or change the return result of the accepted RAM record.

### PFH-FR-003 — Pre-initialization backfill

After a successful read-only media recovery, journal initialization shall copy
all current RAM records, oldest first, into the persistence queue. This covers
faults raised while safety/output modules initialized before storage.

### PFH-FR-004 — Fixed circular journal

The range `0x1000-0x7FFF` shall contain 896 fixed 32-byte record slots. After
the final slot, the next successful or failed append attempt shall wrap to
slot zero. No journal access may leave this range.

### PFH-FR-005 — Stable record format

Each record shall use the version-1 layout frozen in `docs/fram-memory-map.md`.
All multibyte fields shall be explicitly encoded little-endian. Raw C structs
and enum object representations shall never be written to media.

### PFH-FR-006 — Semantic mapping

Fault, event, and state values shall be converted through explicit version-1
mapping functions. An activation record is valid only with the persistent
FAULT state code; a clear record is valid only with the persistent STANDBY
state code. Unsupported values shall be rejected before queueing or ignored
during recovery.

### PFH-FR-007 — CRC and commit marker

CRC-32/ISO-HDLC shall cover bytes `0x00-0x17`. The valid marker shall be
written only after the body has been written and read-back verified. An
invalid, partial, format-invalid, or CRC-invalid record shall never be exposed
as recovered history.

### PFH-FR-008 — Read-only recovery

Initialization shall scan the complete range in bounded 256-byte chunks and
shall perform no media write. It shall count valid, empty/uncommitted, format,
CRC, semantic, and I/O outcomes.

### PFH-FR-009 — Newest-record selection

Persistent record sequence numbers shall use unsigned modulo-32-bit serial
ordering. The selected newest record must be strictly newer than every other
valid record within the half range. Equal sequences, an exact half-range
difference, or a non-transitive/ambiguous valid set shall produce a recovery
conflict and disable journal writes.

### PFH-FR-010 — Next identifiers

An empty journal shall begin with persistent sequence 1, event-bearing boot
session 1, and slot zero. Otherwise the next sequence and boot session shall
be one greater than the recovered newest values. A wrapped boot-session value
of zero shall be replaced with one. Persistent sequence zero is valid after
wrap.

The boot-session field identifies boots that produced journal events; it is
not a complete reset counter when a boot produces no fault record.

### PFH-FR-011 — Fixed queue

The deferred queue shall contain 16 entries. It shall preserve FIFO event
order. A full queue shall reject only the persistence copy, increment a
saturating drop counter, and leave RAM history and safety state unchanged.

### PFH-FR-012 — Cooperative append state machine

`PersistentFaultHistory_Process()` shall execute at most one media read or
write operation per call using these phases:

1. invalidate target marker;
2. write serialized body and CRC;
3. read and verify the uncommitted record;
4. write the valid marker;
5. read and verify the committed record.

The queue head shall be removed only after success or one terminal failed
attempt. The implementation shall not automatically retry a failed event.

### PFH-FR-013 — Failure progress

After a terminal append failure, the target slot and persistent sequence shall
advance before later events. This prevents an ambiguous commit/readback
failure from causing a duplicate sequence on an automatic later append.

### PFH-FR-014 — Recovery behavior

At reset, a fully committed record shall be recoverable even if power failed
before its final runtime verification. A target with an invalid/partial marker
or invalid body shall be ignored. Other older valid slots shall remain usable.

### PFH-FR-015 — Cached diagnostics

The module shall provide a fixed snapshot containing readiness, scan outcome,
queue/phase state, next identifiers, valid-record count, newest record, and
saturating operation/error counters. Snapshot getters shall not access media.

### PFH-FR-016 — UART status

UART command `j` shall print only cached persistent-journal state and the
cached newest record. It shall not scan, append, clear, enter RUNNING, clear a
fault, or change any output. Existing `h` and `x` shall continue to show and
clear only the RAM history.

### PFH-FR-017 — Initialization availability

If `FramDevice` is absent or not ready, journal initialization shall report not
ready, perform no write, and allow the controller to continue. Existing
features do not depend on persistent history for safe operation.

### PFH-FR-018 — Diagnostic counter saturation

Historical counters shall saturate at `UINT32_MAX` in production. Persistent
record sequences and boot sessions are identifiers and may wrap according to
their documented rules.

## Safety Requirements

### PFH-SR-001 — Safety path independence

A persistent queue or media failure shall never undo, reject, delay through
SPI, or clear an accepted system-state transition, fault activation, fault
clear, PWM safe-off, or digital-output safe-off.

### PFH-SR-002 — Output-first processing order

The journal process shall run only after `OutputControl_Process()` and
`PwmControl_Process()` in the main loop. Storage work shall not be inserted
between detection of a critical condition and normal output enforcement.

### PFH-SR-003 — No destructive normal diagnostic

Normal firmware shall provide no journal erase command. RAM history clear
shall not write F-RAM. Future erase/HIL work requires a maintenance image and
an explicit protected scratch/range policy.

### PFH-SR-004 — No implicit fallback mutation

Corrupt or ambiguous media shall disable persistent appends and report the
condition. Firmware shall not erase, reformat, repair, or silently overwrite
the journal during boot.

### PFH-SR-005 — Bounded execution

No heap, blocking delay, unbounded retry, busy-wait policy, storage ISR, or
recursive queue path is permitted. Each normal process call shall perform at
most one bounded `FramDevice_Read()` or `FramDevice_Write()` operation.

## Timing and Resource Requirements

- Recovery reads exactly 112 chunks of at most 256 bytes when media is ready.
- Recovery occurs before delayed watchdog startup.
- Queue submission performs fixed validation and one fixed-size copy only.
- Queue capacity is 16 records.
- Journal capacity is 896 records.
- Append processing performs at most one record phase per main-loop call.
- The existing Storage SPI HAL timeout remains 2 ms per HAL transfer call.
- No dynamic allocation, DMA, or SPI interrupt is introduced.

## Interfaces

- `FaultHistory`: immediate RAM record owner and persistence notification.
- `PersistentFaultHistory`: recovery, queue, append state, snapshots.
- `FramDevice`: bounded media read/write API.
- `CommandHandler`: cached read-only `j` output.
- `main.c`: initialization and late main-loop `Process()` call.
- `FaultManager`: unchanged safety owner; it does not call storage directly.

## Failure Behavior

| Failure | Required behavior |
|---|---|
| F-RAM unavailable | Journal not ready; no write; controller continues |
| Recovery read fails | Journal not ready; no format/erase attempt |
| Invalid/partial marker | Ignore slot and count it |
| Format/semantic/CRC failure | Ignore slot and count exact class |
| Sequence conflict | Disable appends; preserve media |
| Unsupported event | Reject persistence copy; RAM behavior unchanged |
| Queue full | Drop persistence copy and count; RAM/safety unchanged |
| Any append phase fails | Terminal failure, CS cleanup delegated to `FramDevice`, advance identifiers |
| Power loss before commit | Target ignored on next recovery |
| Power loss after complete marker | Record recovered if body/CRC valid |
| UART formatting failure | Report formatting error only |

## Acceptance Criteria

1. Requirements, design, memory map, and full test matrix are frozen first.
2. Existing RAM history, CAN telemetry, and fault safe-off host tests pass.
3. Host tests prove exact bytes, scan/recovery, wrap/conflict, queue behavior,
   phase ordering, failure progress, power cuts, and counter saturation.
4. `FaultHistory_RecordEvent()` contains no media call and remains successful
   when persistence rejects a copy.
5. `git diff --check` and a warning-free clean ARM build pass.
6. All existing and new host executables pass.
7. On the current board without F-RAM, boot and UART `j` report not ready with
   zero journal writes and all outputs safe.
8. Physical-media cases remain HIL REQUIRED until appropriate hardware exists.

## Assumptions and Open Questions

- The selected F-RAM and shared SPI2 profile remain the hardware baseline.
- The 28 KiB allocation and 896-record depth are sufficient for the prototype.
- Uptime timestamps are diagnostic only and reset/wrap naturally.
- Future complete-log export and retention policy need a separate interface
  and privacy/service review.
- A future RTC could add wall-clock correlation only through a new media
  version; it cannot reinterpret version-1 timestamps.
