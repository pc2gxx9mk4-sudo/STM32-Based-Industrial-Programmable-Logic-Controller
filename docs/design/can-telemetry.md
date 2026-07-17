# CAN Telemetry Design

## Architecture Position

```text
STM32 bxCAN / HAL
        ↓
CanService
  ├── raw non-blocking transport
  └── hardware error snapshot
        ↓ sole RX FIFO read
CanDispatcher
  ├── raw diagnostic
  ├── protocol diagnostic
  ├── telemetry echo observer
  └── CanProtocol request handler

Main-loop transmit side
CanProtocol_Process (queued responses first)
        ↓
CanTelemetry_Process (one event or periodic frame)
        ↓
CanService_Send
```

`CanTelemetry` observes application modules and publishes frames. It does not
own controller state, faults, leases, analog conversion, PWM, or CAN hardware.

## Ownership

| Concern | Owner |
|---|---|
| CAN peripheral, mailboxes, REC/TEC, error flags | `CanService` |
| RX FIFO removal | `CanDispatcher` only |
| Stable identifiers, opcodes, page numbers, flag bits | `can_protocol_definition.h` |
| Request validation, response queue, query rate limiting | `CanProtocol` |
| Shared wire encoding | `CanProtocol` encoding helpers |
| Periodic schedule and fault-event queue | `CanTelemetry` |
| Fault activation/clear records | `FaultHistory` |
| Lease ownership and timing | `CanControlLease` |
| Local state and output safety | state machine, fault manager, `PwmControl` |

## Public APIs

### CanTelemetry

```c
bool CanTelemetry_Init(void);
void CanTelemetry_Process(void);
bool CanTelemetry_HandleFrame(const CanFrame *frame);
bool CanTelemetry_IsReady(void);
bool CanTelemetry_GetDiagnostics(CanTelemetryDiagnostics *diagnostics);
```

The diagnostic snapshot contains ready state; sent, skipped, received, and
malformed counts by frame type; fault-event queue and drop counts; current
queue depth; rolling counters; and the last valid received payload for each
telemetry ID.

### CanService extension

```c
bool CanService_GetDiagnostics(CanServiceDiagnostics *diagnostics);
```

The snapshot reads bxCAN ESR only inside `CanService`, updates live REC/TEC and
error-state flags, and returns saturating transport counters.

### CanProtocol extensions

```c
bool CanProtocol_HasPendingResponses(void);
uint8_t CanProtocol_EncodeSystemState(SystemState state);
uint8_t CanProtocol_EncodeFault(FaultId fault);
uint8_t CanProtocol_EncodeAnalogRange(const AnalogMonitorSnapshot *snapshot);
uint8_t CanProtocol_EncodeAnalogQuality(const AnalogMonitorSnapshot *snapshot);
```

The encoding helpers prevent drift between query responses and telemetry.

### CanControlLease safety extension

```c
bool CanControlLease_ForceInvalidate(void);
```

Forced invalidation clears ownership and token without creating a normal
release ACK. `CanProtocol` combines it with immediate PWM safe-off and a
STANDBY request on a newly observed bus-off entry.

## Static Data

`CanTelemetry` uses:

- Three periodic schedule timestamps
- Independent status, analog, diagnostic, and event rolling counters
- An eight-entry static fault-event queue
- Retry count and next-retry timestamp for the queue head
- Baselines for fault-history sequence, communication-timeout count, and CAN
  bus-off-entry count
- Saturating diagnostic counters
- Four last-received loopback payloads

No dynamic allocation or unbounded list is used.

## Initialization Flow

1. CubeMX initializes CAN hardware.
2. Application state, fault history, analog, output, and PWM modules initialize.
3. Raw and protocol diagnostic modules initialize without transmitting.
4. `CanService_Init()` configures filters and starts CAN.
5. `CanProtocol_Init()` initializes the lease, response queue, duplicate cache,
   and query rate limiters.
6. `CanTelemetry_Init()` validates dependencies, snapshots existing history and
   counters, queues a watchdog-reset event only when appropriate, and schedules
   the first periodic due times.
7. `CanDispatcher_Init()` becomes the sole RX owner after every handler is ready.

Initialization failure leaves telemetry not ready and does not alter outputs.

## Main-Loop Order

```text
safety / analog monitoring
→ CanDispatcher_Process
→ raw and protocol diagnostic timers
→ CanProtocol_Process
→ CanTelemetry_Process
→ UART command handling
→ output / PWM processing
→ indicators / watchdog
```

Protocol responses are attempted before telemetry. `CanTelemetry_Process()`
also checks the protocol pending-response flag, so a mailbox race cannot let
periodic traffic overtake an ACK/NACK retained in the response queue.

## Periodic Scheduler

Each frame type stores its last scheduling baseline. A frame becomes due when:

```c
(uint32_t)(now_ms - last_schedule_ms) >= period_ms
```

When due, the scheduler advances that frame's baseline to `now_ms` before the
non-blocking send attempt. This prevents a busy mailbox from causing a tight
retry loop. The priority is status, analog, then diagnostic. Only one send is
attempted per process call. A successful send advances that frame's rolling
counter; a failed send increments its skipped counter.

Periodic transmission pauses while a raw or protocol loopback diagnostic is
pending. Schedule baselines are refreshed while paused so completion does not
cause catch-up traffic.

## Payload Construction

All frames are zero-initialized, use a standard identifier, and set DLC 8.
Little-endian writers accept a bounded integer and explicit destination bytes.

### Status

The builder reads state, fault, PWM channel 0, output-enabled state, analog
validity, lease remaining time, reset cause, and `CanServiceDiagnostics`.
Lease remaining time uses `(remaining_ms + 9) / 10`, then saturates at 255.

### Analog

The builder reads one `AnalogMonitorSnapshot`, clamps `voltage_mv` to 16 bits,
and uses shared range/quality encoding helpers. INITIALIZING maps to NOT_VALID.

### Diagnostic

The builder combines live REC/TEC, saturated protocol counts, duplicate count,
lease state, and occurrence flags. A counter that has ever become nonzero keeps
its occurrence flag set for the current boot.

## Fault-Event Collection

At initialization, the newest retained fault-history sequence becomes the
baseline. Later processing scans at most `FAULT_HISTORY_CAPACITY` chronological
records and enqueues unseen activation/clear records.

The process also compares current protocol communication-timeout count and CAN
bus-off-entry count with stored baselines. A watchdog reset can enqueue one boot
event. Every accepted event receives a telemetry-local sequence and a lower
24-bit uptime timestamp.

The queue head is sent before periodic traffic. A failed event waits 10 ms
before retry. Three failed attempts drop the event and increment a saturating
counter. Collection and drop behavior never delay the module that raised the
fault.

## Query Handling and Rate Limiting

`CanProtocol` keeps one limiter state per telemetry query opcode:

```c
typedef struct {
    bool accepted_once;
    uint32_t last_accepted_tick_ms;
} CanProtocolRateLimiter;
```

Request validation and duplicate classification occur first. Reserved fields
and page bounds are validated before rate limiting. The first valid request is
accepted. Later requests use wraparound-safe unsigned subtraction. A request
inside its interval returns `RATE_LIMITED`. An identical duplicate replays the
cached response without consuming another limiter decision.

`GET_ANALOG` reuses the periodic analog quality encoding. Diagnostic pages 0
through 12 return one saturated LE16 counter and page 13 returns live REC/TEC.

## Receive Routing and Internal Loopback

`CanDispatcher` remains the only `CanService_TryReceive()` caller. Routing
order is:

1. Raw loopback diagnostic ID
2. Protocol response diagnostic ID
3. Telemetry IDs `0x241`, `0x261`, `0x281`, `0x2A1`
4. Protocol request ID `0x201`
5. Unhandled count

`CanTelemetry_HandleFrame()` claims a configured telemetry ID even when DLC or
version is malformed. Valid frames update per-type received counters and a
last-frame copy. Malformed frames increment a counter. Neither path executes a
command or changes application state.

## CAN Service Diagnostics

`CanService` updates transport counters on each send and receive attempt. It
polls ESR from the initialized CAN handle to populate:

- REC and TEC
- error-warning, error-passive, and bus-off active flags
- latched bus-off-observed flag
- transition-entry counters for warning, passive, and bus-off

Entry counters increment only on false-to-true transitions. All historical
counters saturate. The module never exposes HAL error codes on the CAN wire.

## Bus-Off Safe Path

`CanProtocol_Process()` observes the service bus-off-entry counter. On each new
entry it performs:

```text
active lease?
  → CanControlLease_ForceInvalidate
  → PwmControl_ForceSafeOff
  → if RUNNING, request STANDBY
  → increment protocol internal error only if transition fails
```

The output path does not wait for a telemetry frame or CAN recovery. The fault
event is separately queued best effort by `CanTelemetry`. Recovery does not
recreate the lease or restore PWM.

## Diagnostics and UART

UART command `t` prints a read-only telemetry snapshot including sent/skipped
counts, received loopback counts, malformed count, event queue/drop counts, and
live CAN REC/TEC/error flags. It neither starts a test nor changes state.

On-target validation waits for naturally scheduled internal-loopback telemetry
and then uses `t`. Host tests inject mocked states and events for cases that
would be unsafe or unavailable on the board.

## Concurrency and ISR Considerations

- No telemetry function is called from an ISR.
- ADC ISR behavior remains limited to sample handoff.
- CAN RX remains polled through the dispatcher in the cooperative main loop.
- Shared snapshots are copied through existing module APIs.
- No printing, queue scanning, or protocol processing occurs in an ISR.

## Error Handling

- Invalid dependencies keep telemetry not ready.
- Null output pointers return false.
- Invalid telemetry IDs return false so another dispatcher handler may claim
  them.
- Assigned IDs with malformed payloads are claimed and counted.
- Failed periodic sends are skipped; event sends use bounded retries.
- Queue overflow and counter saturation preserve deterministic execution.
- Encoding failure uses UNKNOWN/NOT_VALID wire values rather than raw enums.

## Rejected Alternatives

- Direct receive calls from telemetry: rejected because they violate dispatcher
  FIFO ownership.
- Blocking until a mailbox is free: rejected because it can delay safety and
  watchdog work.
- Dynamic event storage: rejected because memory and timing would be
  nondeterministic.
- Sending all overdue frames in one call: rejected because work and burst size
  would be less predictable.
- Replaying all existing fault history at boot: rejected because it can flood
  stale events; current state is already present in status.
- Casting internal enums onto the wire: rejected because internal refactoring
  would silently change protocol compatibility.
- Making analog readiness a global RUN interlock: rejected because current
  system requirements do not designate the prototype analog input as a
  universal run-permission input.
