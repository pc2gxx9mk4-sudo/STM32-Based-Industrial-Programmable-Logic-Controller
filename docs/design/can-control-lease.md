# CAN Control Lease Design

## Architecture Position

```text
CAN1 / STM32 HAL
        ↓
CanService
        ↓  sole FIFO read
CanDispatcher
        ↓
CanProtocol
  ├── validation and response queue
  ├── duplicate cache
  ├── CanControlLease
  ├── SystemStateMachine
  ├── FaultManager / SafetyInput
  └── PwmControl
        ↓
queued CAN response
```

`CanControlLease` owns only lease state and timing. It does not transmit CAN
frames or modify controller outputs. `CanProtocol` owns wire validation,
command dispatch, response construction, duplicate behavior, and consumption
of the lease-expiration event.

## Ownership

| Concern | Owner |
|---|---|
| CAN peripheral and raw frames | `CanService` |
| RX FIFO removal | `CanDispatcher` only |
| Wire constants | `can_protocol_definition.h` |
| Request validation and responses | `CanProtocol` |
| Lease state and token | `CanControlLease` |
| State transitions | `SystemStateMachine` |
| Active fault and clear decision | `FaultManager` |
| Debounced interlock | `SafetyInput` |
| PWM target, applied value, timer compare | `PwmControl` |
| Safe loopback test sequencing | `CanProtocolDiagnostic` |

## Public APIs

### CanControlLease

```c
void CanControlLease_Init(void);

CanControlLeaseResult CanControlLease_Acquire(
    uint8_t client_id,
    uint16_t requested_duration_ms,
    uint8_t *session_token,
    uint16_t *effective_duration_ms
);

CanControlLeaseResult CanControlLease_Renew(
    uint8_t client_id,
    uint8_t session_token
);

CanControlLeaseResult CanControlLease_Release(
    uint8_t client_id,
    uint8_t session_token
);

void CanControlLease_Process(void);
bool CanControlLease_IsOwnedBy(uint8_t client_id, uint8_t session_token);
bool CanControlLease_ConsumeExpirationEvent(void);
bool CanControlLease_GetSnapshot(CanControlLeaseSnapshot *snapshot);
```

### PwmControl safety extension

```c
void PwmControl_ForceSafeOff(void);
```

The safe-off API clears requested and applied state immediately, writes compare
zero when the PWM channel is initialized, and resets ramp timing. Ordinary duty
changes continue to use `PwmControl_SetDutyPercent()` plus the non-blocking
`PwmControl_Process()` ramp.

## Lease State Machine

```text
UNINITIALIZED
    │ Init
    ▼
IDLE ── valid acquire ──> ACTIVE
 ▲                         │
 │ valid release           │ valid keepalive
 │                         └───────────────┐
 │                                         │ refresh tick
 │                                         ▼
 │              duration elapsed      ACTIVE
 │                     │
 │                     ▼
 └──── consume event ─ EXPIRED_PENDING
```

`EXPIRED_PENDING` prevents a new acquisition until `CanProtocol` performs the
local fail-safe action and consumes the event. This avoids applying a stale
timeout event to a newly granted owner.

## Internal Data Structures

The lease state contains:

- initialized, active, and expiration-event flags
- active client and token
- next nonzero token candidate
- accepted duration and last refresh tick
- saturating acquire, renew, release, expire, forced-invalidation, and reject
  counters

`CanControlLease_ForceInvalidate()` clears an active owner without representing
a client release. CAN protocol bus-off handling combines this operation with
`PwmControl_ForceSafeOff()` and a STANDBY request; it never restores ownership
automatically after communication recovery.

The protocol contains:

- a four-frame static response queue
- one duplicate cache entry containing client, sequence, all eight request
  bytes, the complete generated response, and a timestamp
- saturating protocol diagnostic counters

No structure uses dynamic memory.

## Wire Encoding

Multi-byte protocol values are little-endian. Successful ACQUIRE_CONTROL uses:

```text
data[5] = session token
data[6] = effective_duration_ms & 0xFF
data[7] = effective_duration_ms >> 8
```

Successful KEEPALIVE uses the same placement for the current token and
remaining milliseconds. Successful SET_PWM_DUTY uses byte 5 as zero, byte 6 as
accepted requested duty, and byte 7 as current applied duty.

All responses are zero-initialized before command-specific bytes are written.
Malformed short frames receive deterministic sequence/opcode/client echoes for
the bytes that were actually present, and the result byte is always assigned.

## Request Processing Flow

```text
CanDispatcher_Process
  → CanProtocol_HandleFrame
    → validate ID/type
    → create zeroed deterministic response
    → validate ready, DLC, version, client
    → require response-queue capacity
    → classify duplicate
       ├── identical: replay cached response
       ├── conflict: queue DUPLICATE_CONFLICT
       └── new: dispatch command
    → assign result byte
    → queue response
    → update duplicate cache only after queue success
```

The response-capacity check precedes command dispatch, so a state-changing
command is never applied when its response cannot be retained.

## Command Handling

### Acquisition

The protocol validates reserved bytes, decodes the 16-bit duration, and calls
`CanControlLease_Acquire()`. The lease module resolves zero to the default,
checks limits and exclusivity, generates a nonzero token, and records the
current tick.

### Renewal

KEEPALIVE validates the owner and token, updates the last-refresh tick, and
returns the unchanged token plus the remaining duration.

### Release

RELEASE_CONTROL validates and clears ownership, then calls
`PwmControl_ForceSafeOff()`. If RUNNING, it requests STANDBY. The response is
successful only after the local safe path has run.

### Protected controller commands

- RUN: validate owner, active fault, debounced safety input, and STANDBY state.
  Analog initialization alone is not a global interlock in the current system
  requirements; confirmed analog faults still reject RUN.
- STANDBY: force safe off before requesting the state transition.
- CLEAR_FAULT: validate owner and delegate the clear decision to FaultManager.
- SET_PWM_DUTY: validate owner, range, active fault, and PWM readiness; update
  only the requested target and let normal PWM processing enforce state and
  ramp behavior.

## Immediate Safe-Off Flow

```text
release / lease timeout / STOP / critical fault
        ↓
PwmControl_ForceSafeOff
  requested = 0
  applied = 0
  CCR1 = 0 when initialized
  ramp baseline = current tick
        ↓
request STANDBY when currently RUNNING
```

`SystemStateMachine` invokes the safe-off API before accepting an event that
leaves RUNNING or enters FAULT. `CanProtocol` also invokes it directly for
release and timeout so a target is cleared even if the controller is already
in STANDBY.

If a state transition unexpectedly fails, the output remains forced off and
the protocol records an internal error rather than restoring the old target.

## Initialization Order

Relevant startup order:

1. CubeMX GPIO, UART, CAN, ADC, and TIM initialization
2. SystemStateMachine
3. FaultManager and monitoring modules
4. PwmControl in safe zero state
5. CAN diagnostics, without transmitting
6. CanService
7. CanProtocol, including CanControlLease initialization
8. CanDispatcher after all handlers are ready
9. Transition to STANDBY
10. CommandHandler and watchdog

## Main-Loop Order

Relevant processing order:

1. Safety and analog monitoring
2. CanDispatcher, at most one received frame
3. Raw and protocol diagnostics
4. CanProtocol lease supervision and at most one queued response send
5. UART command processing
6. Output and PWM ordinary processing
7. Indicator and watchdog

The immediate safe-off API removes reliance on reaching step 6 before a
critical shutdown takes effect.

## Duplicate Cache Behavior

The cache remains active for 1000 ms using unsigned tick subtraction.

- Same client + same sequence + identical eight bytes: increment duplicate
  counter and queue the cached response without executing the command.
- Same client + same sequence + different bytes: return
  `DUPLICATE_CONFLICT`; preserve the original cache entry.
- Different client or sequence: process as a new request.
- Cache age at least 1000 ms: process as a new request.

Only one entry is retained. This satisfies the protocol 1.0 minimum but is a
known limit for future high-latency multi-client gateways.

## Concurrency and ISR Considerations

- CAN business logic runs in the cooperative main loop.
- The dispatcher is the only FIFO consumer.
- No protocol, lease, or diagnostic logic runs inside an ISR.
- ADC ISR work remains limited to storing a sample and setting a flag.
- Static state is accessed in bounded main-loop operations.
- Tick comparisons use unsigned subtraction.

## Error Handling

- Invalid external input returns a stable protocol result code and changes no
  protected state.
- Lease expiration is local and independent of CAN TX success.
- Queue full prevents command dispatch.
- Failed CAN sends retain the response for retry and increment a counter.
- Counters saturate rather than wrap.
- Diagnostic cleanup releases only a lease owned by one of its reserved test
  clients.
- Unknown internal enum values map to explicit protocol fallback codes.

## Resource Limits

| Resource | Limit |
|---|---:|
| CAN request/response payload | 8 bytes |
| Response queue | 4 frames |
| Requests removed per loop | 1 |
| Response sends attempted per loop | 1 |
| Duplicate cache | 1 request/response pair |
| Duplicate interval | 1000 ms |
| Lease range | 100–5000 ms |

## Diagnostics

The on-target suite contains the seven Phase 1 cases plus fourteen safe Phase 2
cases:

1. Acquire control
2. Identical duplicate acquire
3. Same-sequence conflict
4. Competing-client busy
5. Invalid-token keepalive
6. Valid keepalive
7. Release
8. Keepalive after release
9. Default lease acquisition
10. Release of the default lease
11. Below-minimum duration rejection
12. Above-maximum duration rejection
13. Short lease acquisition
14. Timeout invalidation

The suite runs only from a safe STANDBY precondition and never calls RUN,
CLEAR_FAULT, or SET_PWM_DUTY.

## Rejected Alternatives

### Lease duration in one 10 ms byte

Rejected because 5000 ms requires the value 500, which does not fit in one
byte. Protocol 1.0 uses a 16-bit millisecond value.

### Delayed safe-off through ordinary PWM processing

Rejected because release, timeout, fault, or stop must not depend on reaching a
later main-loop phase.

### Direct timer writes from CanProtocol

Rejected because timer and applied-duty ownership belongs to PwmControl.

### Multiple FIFO consumers

Rejected because competing reads make frame ownership nondeterministic.

### Automatic actuator tests on the development board

Rejected for the default diagnostic because attached hardware and maintenance
interlock state cannot be assumed.
