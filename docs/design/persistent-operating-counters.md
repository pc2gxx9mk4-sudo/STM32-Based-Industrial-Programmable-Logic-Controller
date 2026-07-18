# Persistent Operating Counters Design

## Architecture Position and Ownership

`PersistentOperatingCounters` is an application-layer observer and F-RAM
format owner. `PersistentStorageScheduler` is the small main-loop arbitration
layer that always performs counter observation, then grants persistence work
to the fault journal before the counters. The counter module receives already
interpreted reset cause, state, and tick values; it does not own RCC flags, the
system state machine, SPI2, GPIO, or output control.

```text
ResetDiagnostics + SystemStateMachine + HAL_GetTick
                         |
                         v
             PersistentOperatingCounters
                         |
                         v
                    FramDevice
                         |
                         v
                 StorageSpiBus / SPI2
```

The main loop calls the scheduler only after safe outputs have been enforced.
Pending fault-journal work has priority, limiting persistence scheduling to one
high-level F-RAM operation per loop.

## Public API

```c
bool PersistentOperatingCounters_Init(
    ResetCause reset_cause,
    SystemState initial_state,
    uint32_t now_ms
);

void PersistentOperatingCounters_Observe(
    SystemState current_state,
    uint32_t now_ms
);

void PersistentOperatingCounters_Process(uint32_t now_ms);

bool PersistentOperatingCounters_HasPendingWork(void);

bool PersistentOperatingCounters_GetSnapshot(
    PersistentOperatingCountersSnapshot *snapshot
);
```

`Init()` performs only reads, reconstructs state, applies the current boot in
RAM, and marks a boot checkpoint pending. `Observe()` updates only RAM and
pending flags. `Process()` advances at most one write phase. `GetSnapshot()`
copies RAM only.

## Frozen Media Format

F-RAM `0x0400-0x07FF` contains eight 128-byte circular records. All multibyte
fields are little-endian.

| Offset | Size | Field | Format 1 rule |
|---:|---:|---|---|
| `0x00` | 4 | magic | `0x544E4349` (`ICNT`) |
| `0x04` | 2 | media version | `0x0001` |
| `0x06` | 2 | record length | `0x0080` |
| `0x08` | 4 | generation | modulo-32-bit serial |
| `0x0C` | 4 | boot count | saturating |
| `0x10` | 8 | accumulated RUN ms | saturating |
| `0x18` | 4 | RUN entry count | saturating |
| `0x1C` | 4 | RUN exit count | saturating |
| `0x20` | 4 | interrupted RUN count | saturating |
| `0x24` | 4 | unknown reset count | saturating |
| `0x28` | 4 | power/brownout reset count | saturating |
| `0x2C` | 4 | pin reset count | saturating |
| `0x30` | 4 | software reset count | saturating |
| `0x34` | 4 | independent-watchdog reset count | saturating |
| `0x38` | 4 | multiple reset count | saturating |
| `0x3C` | 1 | last reset cause | explicit code 0-5 |
| `0x3D` | 1 | RUNNING at commit | 0 or 1 |
| `0x3E` | 2 | reserved | zero |
| `0x40` | 56 | reserved expansion | zero |
| `0x78` | 4 | record CRC32 | CRC-32/ISO-HDLC over `0x00-0x77` |
| `0x7C` | 4 | commit marker | `0xA75BC43D` |

The invalid marker is zero. Every valid-marker byte is nonzero. Any change to
an offset, size, encoding, CRC coverage, or semantic rule requires a reviewed
format migration.

## Recovery and Generation Ordering

Initialization reads every fixed record once. A record with no valid commit
marker is empty or interrupted. A committed record is accepted only after all
fixed fields, semantic values, reserved zeros, and CRC are checked.

Generation `a` is newer than `b` when unsigned `(a - b)` is nonzero and less
than `0x80000000`. An exact half-range difference is ambiguous. Equal
generations are allowed only for byte-identical records; different content is
a conflict. Any conflict disables writing rather than selecting a record by
slot position.

The next record uses the slot after the newest valid record and generation
`newest + 1`. With no valid record, slot zero and generation one are used.

## Runtime State

The module retains:

- recovered and current logical counters;
- last observed system state and tick;
- RUN interval start and last checkpoint tick;
- active serialized record and target slot;
- pending/coalesced update state;
- write phase, retry deadline, and consecutive failure count;
- saturated diagnostic counters.

The reported accumulated RUN time includes the current uncheckpointed RUNNING
interval. The serialized value captures the interval through the instant that
the record is prepared.

## State Observation

```text
not RUNNING -> RUNNING
    increment RUN entry count
    remember start/checkpoint tick
    request checkpoint with running_at_commit=1

RUNNING -> RUNNING and elapsed >= 10 s
    fold elapsed into accumulated time
    advance interval origin
    request checkpoint with running_at_commit=1

RUNNING -> any other state
    fold final elapsed into accumulated time
    increment RUN exit count
    request checkpoint with running_at_commit=0
```

Unsigned tick subtraction handles wraparound. State observation only mutates
RAM and pending flags; it never accesses SPI.

## Cooperative Write State Machine

```text
IDLE
  -> INVALIDATE marker
  -> WRITE body bytes 0x00-0x7B
  -> VERIFY body
  -> COMMIT marker
  -> VERIFY commit
  -> IDLE
```

Each `Process()` call executes at most one F-RAM operation. The prior committed
records are not modified. State changes while a record is active set the
coalesced-pending flag, causing a later record to capture the newer state.

On failure the active record is abandoned without invalidating old records.
The current RAM state remains pending. Retry is delayed 1,000 ms; after three
consecutive failed attempts, writes are disabled until reset. A successful
commit clears the consecutive failure count.

## Initialization and Main-Loop Order

Initialization:

```text
ResetDiagnostics_CaptureAndClear
HAL and CubeMX peripheral initialization
SystemStateMachine_Init
StorageSpiBus_Init
FramDevice_Init
PersistentConfiguration_Init
PersistentFaultHistory_Init
PersistentOperatingCounters_Init
CommandHandler_Init
WatchdogManager_Init
```

Normal loop:

```text
safety / measurements / communications / commands
OutputControl_Process
PwmControl_Process
PersistentStorageScheduler_Process
    PersistentOperatingCounters_Observe
    if fault-journal work pending:
        PersistentFaultHistory_Process
    else if counter work pending:
        PersistentOperatingCounters_Process
status indication
watchdog refresh
```

The module is cooperative bare-metal code; FreeRTOS is not introduced.

## Concurrency and ISR Considerations

No API is called from an ISR. Reset cause is captured before RCC flags are
cleared, then passed as a stable enum. SPI transfers remain synchronous but
bounded inside one cooperative media operation. No dynamic memory or locking
is required because the main loop is the sole mutator.

## Diagnostics

The snapshot exposes readiness, recovery conflict, write phase, newest slot
and generation, logical counters, active RUN state, checkpoint pending state,
scan results, write attempts, successes, failures, verification failures,
retry state, and write-disabled state. UART reads the cached snapshot only and
does not start a write or change operating state.

## Rejected Alternatives

- **Write on every loop:** excessive traffic and unbounded interference with
  control work.
- **Write directly from state transitions:** adds SPI latency to safety paths.
- **Single in-place counter record:** a torn write can destroy the only copy.
- **Two large configuration-style slots:** valid but provides fewer historical
  recovery points without reducing implementation risk.
- **32-bit accumulated milliseconds:** wraps after about 49.7 days.
- **RTC-based hours:** no approved RTC source or backup-power design exists.
- **Automatic conflict repair:** destroys evidence and can select the wrong
  history after corruption.
