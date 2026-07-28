# Persistent Fault History Design

## Status and Scope

Status: IMPLEMENTED; SOFTWARE VERIFIED; PHYSICAL HIL OPEN

This module adds a deferred, power-loss-tolerant F-RAM journal behind the
existing RAM `FaultHistory`. It does not turn storage into a safety dependency
and does not erase, export, or replay the journal through field protocols.

## Architecture Position

```text
FaultManager accepted transition
        |
        v
FaultHistory_RecordEvent
  - immediate 16-record RAM ring
  - original return behavior
  - fixed-copy notification only
        |
        v
PersistentFaultHistory queue (16)
  - no SPI in notification path
  - pre-init RAM backfill
        |
        v
late main-loop PersistentFaultHistory_Process
  - one append phase per call
        |
        v
FramDevice -> StorageSpiBus -> SPI2 F-RAM
```

## Ownership

| Resource/state | Owner |
|---|---|
| Current-boot 16-record RAM ring | `FaultHistory` |
| Fault activation/clear policy | `FaultManager` |
| Persistent queue, scan, identifiers, append phase | `PersistentFaultHistory` |
| `0x1000-0x7FFF` record format | `PersistentFaultHistory` |
| F-RAM opcodes and bounds | `FramDevice` |
| SPI2 and both chip selects | `StorageSpiBus` |
| Cached UART rendering | `CommandHandler` |

No ISR accesses the journal or its queue.

## Public API

```c
typedef enum
{
    PERSISTENT_FAULT_HISTORY_PHASE_IDLE = 0,
    PERSISTENT_FAULT_HISTORY_PHASE_INVALIDATE,
    PERSISTENT_FAULT_HISTORY_PHASE_WRITE_BODY,
    PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_BODY,
    PERSISTENT_FAULT_HISTORY_PHASE_COMMIT,
    PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_COMMIT
} PersistentFaultHistoryPhase;

typedef struct
{
    uint32_t sequence;
    uint32_t boot_session_id;
    uint32_t timestamp_ms;
    FaultId fault;
    FaultHistoryEventType event_type;
    SystemState state_after_event;
} PersistentFaultHistoryRecord;

bool PersistentFaultHistory_Init(void);
bool PersistentFaultHistory_QueueRecord(
    const FaultHistoryRecord *record);
void PersistentFaultHistory_Process(void);
bool PersistentFaultHistory_GetSnapshot(
    PersistentFaultHistorySnapshot *snapshot);
bool PersistentFaultHistory_GetNewestRecord(
    PersistentFaultHistoryRecord *record);
const char *PersistentFaultHistory_PhaseToString(
    PersistentFaultHistoryPhase phase);
```

`QueueRecord()` validates and copies only. It has no access to `FramDevice`.
The RAM caller ignores its result because persistence is diagnostic, not part
of the accepted fault-transition transaction.

## Version-1 Media Record

Each slot is 32 bytes. The complete layout is also frozen in
`docs/fram-memory-map.md`.

| Offset | Size | Field | Encoding |
|---:|---:|---|---|
| `0x00` | 4 | magic | LE `0x544C4649` (`49 46 4C 54`, `IFLT`) |
| `0x04` | 2 | media version | LE 1 |
| `0x06` | 2 | record length | LE 32 |
| `0x08` | 4 | persistent sequence | LE modulo-32-bit |
| `0x0C` | 4 | event-bearing boot session | LE modulo-32-bit, nonzero |
| `0x10` | 4 | uptime timestamp ms | LE |
| `0x14` | 1 | fault code | explicit mapping 1-6 |
| `0x15` | 1 | event code | 1 activated, 2 cleared |
| `0x16` | 1 | state code | 1 STANDBY, 3 FAULT |
| `0x17` | 1 | reserved | zero |
| `0x18` | 4 | record CRC32 | over bytes `0x00-0x17` |
| `0x1C` | 4 | commit marker | LE `0xA65AC33C` |

The invalid marker is zero. Every byte of the valid marker is nonzero, so a
prefix written over the invalid marker cannot equal a complete commit.

The media fault mapping is deliberately independent of compiler enum width:

| Code | Fault |
|---:|---|
| 1 | diagnostic test |
| 2 | safety input |
| 3 | analog undervoltage |
| 4 | analog overvoltage |
| 5 | output control |
| 6 | analog measurement invalid |

Adding a fault requires an explicit mapping review. Existing codes shall not
be renumbered.

## Initialization and Recovery

Initialization first resets runtime queue/diagnostics and obtains the
`FramDevice` snapshot. If media is unavailable, it returns false without
calling read or write.

When media is ready, it reads the 28 KiB range as 112 fixed 256-byte chunks.
Each chunk contains eight slots. Validation classifies every slot:

```text
commit == 0 or other non-valid value -> uncommitted/empty
valid commit + wrong fixed field     -> format failure
valid commit + unsupported mapping   -> semantic failure
valid commit + wrong CRC             -> CRC failure
otherwise                            -> valid candidate
```

A tentative newest record is selected with serial comparison. A second pass
over the valid candidate metadata proves that it is strictly newer than every
other valid record. Duplicate sequences, half-range differences, or an
ambiguous/non-transitive set disable the journal without modifying media.

On success:

- no valid record: next slot 0, next sequence 1, boot session 1;
- valid newest record: next slot `(newest_slot + 1) % 896`, next sequence
  `newest.sequence + 1`, and boot session `newest.boot_session + 1` with zero
  replaced by one.

The cached newest record remains available without later media access.

Finally, initialization reads the existing RAM history oldest-to-newest and
queues each supported current-boot record. It does not append during init.

## Queue

The queue is a 16-entry static FIFO containing timestamp, fault, event, and
state. Persistent sequence and boot session are assigned only when an entry
becomes the active append, preserving FIFO order while avoiding identifier
reuse after terminal failures.

Queue overflow drops the persistent copy, increments a saturating counter, and
does not modify RAM history. Unsupported records are similarly rejected and
counted.

## Append State Machine

```text
IDLE with queue data
  -> serialize head using next sequence/session/slot
  -> INVALIDATE

INVALIDATE
  -> write zero marker
  -> WRITE_BODY

WRITE_BODY
  -> write bytes 0x00-0x1B
  -> VERIFY_BODY

VERIFY_BODY
  -> read full slot
  -> require exact body and invalid marker
  -> COMMIT

COMMIT
  -> write valid marker
  -> VERIFY_COMMIT

VERIFY_COMMIT
  -> read full slot
  -> require exact committed record
  -> success
```

Each `Process()` call executes at most one read or write. Success updates the
cached newest record and valid count, advances slot/sequence, removes the queue
head, and returns to IDLE.

Any media or verification failure is terminal for that event. The state
machine increments the exact failure counters, advances slot/sequence, removes
the queue head, and returns to IDLE. It does not retry. This rule handles the
case where a commit completed physically but the final read failed: later
events cannot reuse the possibly committed sequence.

At reboot the read-only scan is the authority. A committed record that missed
final runtime verification is recovered; an incomplete record is ignored.

## FaultHistory Integration

`FaultHistory_RecordEvent()` writes its RAM record first. It then calls
`PersistentFaultHistory_QueueRecord(record)` and deliberately ignores the
result. There is no SPI or journal processing in this function.

`FaultHistory_Clear()` remains RAM-only. It neither queues an erase event nor
accesses F-RAM. Existing CAN telemetry continues to consume only the RAM ring
and therefore does not replay old persistent events at boot.

## Initialization Order

```text
SystemStateMachine_Init
FaultHistory_Init
FaultManager_Init
safety/input/output/PWM owners
StorageSpiBus_Init
FramDevice_Init
PersistentConfiguration_Init
PersistentFaultHistory_Init  -> read-only scan and RAM backfill
communication modules
CommandHandler_Init
WatchdogManager_Init
```

If an output/safety initialization fault is recorded before journal init, the
RAM backfill captures it after successful recovery.

## Main-Loop Order

```text
safety/input/analog processing
communications and commands
OutputControl_Process
PwmControl_Process
PersistentFaultHistory_Process
status indication
watchdog refresh
```

This preserves output enforcement ahead of optional storage work.

## Concurrency and ISR Considerations

- All queue, scan, and append operations run in main context.
- `FaultHistory_RecordEvent()` is not an ISR API.
- No SPI IRQ, DMA callback, console call, or CAN callback touches the journal.
- Snapshot copies are fixed and contain no pointers.
- No API is reentrant; nested storage ownership remains rejected below this
  module by `StorageSpiBus`.

## Resource Limits

| Resource | Limit |
|---|---:|
| Journal bytes | 28,672 |
| Slot size | 32 |
| Slot count | 896 |
| Scan chunk | 256 bytes static |
| Deferred queue | 16 records |
| Active append | 1 record |
| Media operations per `Process()` | at most 1 |
| Heap / SPI IRQ / DMA | none |

## Diagnostics

The snapshot includes initialized/ready/conflict flags, phase, queue depth,
valid record count, next slot/sequence/session, newest-record validity, scan
classes, queued/dropped/unsupported counts, successful/failed appends, I/O and
verification failures, and recovered-after-reset evidence.

UART `j` prints the snapshot and cached newest record only. It performs no
media access. UART `h` and `x` retain their current RAM-only meaning.

## Error Handling

| Error | Response |
|---|---|
| Media not ready | Journal disabled; no scan/write |
| Scan I/O error | Journal disabled; preserve media |
| Invalid slot | Ignore and classify |
| Sequence conflict | Journal disabled; preserve media |
| Queue overflow | Drop persistent copy; RAM/safety unchanged |
| Append write/read failure | Terminal drop; advance identifier/slot |
| Body mismatch | Do not commit; terminal drop |
| Final mismatch | Terminal drop; reboot scan later determines commit |
| Counter limit | Saturate |
| UART format error | Print error only |

## Rejected Alternatives

- Writing F-RAM directly from `FaultHistory_RecordEvent()`: adds media latency
  and failure to the accepted safety-transition path.
- Replacing the RAM ring: breaks existing CAN/UART behavior and makes media a
  runtime dependency.
- One mutable header with head/count: becomes a high-frequency single point of
  torn-write failure.
- Erasing/reformatting ambiguous media automatically: destroys audit evidence.
- Retrying a failed append forever: can starve the cooperative main loop and
  can duplicate an ambiguously committed sequence.
- Replaying persistent events into CAN telemetry: can flood the bus and
  confuse historical events with live fault transitions.
- Wall-clock timestamps: no retained RTC source is currently approved.
- Variable-length records: add parsing and recovery complexity without value
  for the fixed fault event schema.
