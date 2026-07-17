# CAN Telemetry Requirements

## Document Control

| Item | Value |
|---|---|
| Module | CAN periodic telemetry, fault events, diagnostic queries, and rate limiting |
| Protocol version | 1.0 (`0x10`) |
| Target | STM32F446RET6 on NUCLEO-F446RE |
| Status | Frozen for Phase 3 implementation |
| Date | 2026-07-17 |

## Problem Statement

The controller needs bounded, non-blocking CAN observability without weakening
the command-response path or changing actuator state. A supervisor must be able
to monitor controller state, the protocol-1.0 PWM compatibility channel,
analog measurements, fault transitions, CAN error state, and diagnostic
counters. Telemetry failure must never delay local safety processing.

## Scope

### In Scope

- Periodic status telemetry on CAN ID `0x241`
- Periodic analog telemetry on CAN ID `0x261`
- Best-effort fault-event telemetry on CAN ID `0x281`
- Periodic diagnostic telemetry on CAN ID `0x2A1`
- `GET_ANALOG` and `GET_DIAGNOSTICS` command implementation
- Exact diagnostic-page layouts for protocol 1.0
- Rate limiting for `GET_STATUS`, `GET_ANALOG`, and `GET_DIAGNOSTICS`
- CAN transport snapshots including error counters and error-state flags
- Command-response transmit priority over periodic telemetry
- Internal-loopback routing through `CanDispatcher`
- Safe UART reporting and host-unit coverage
- A conservative periodic CAN bus-load budget

### Out of Scope

- External CAN transceiver, termination, and two-node validation
- Automatic bus-off recovery or automatic return to RUNNING
- Restrictive production CAN acceptance filters
- Authentication, encryption, or hostile-network denial-of-service protection
- Persistent telemetry counters across reset
- Remote configuration of telemetry periods
- Automatic target tests that enter RUNNING, clear faults, or request nonzero PWM
- Telemetry for PWM channels 1 through 3; protocol 1.0 reports compatibility
  channel 0 only

## Functional Requirements

### CAN-TEL-FR-001 — Initialization

`CanTelemetry_Init()` shall succeed only after `CanService` and `CanProtocol`
are ready. Initialization shall clear telemetry counters and queues, take a
baseline of existing fault history and protocol diagnostics, and schedule the
first periodic frames without transmitting immediately.

Initialization shall not acquire control, enter RUNNING, clear a fault, or
change any output request.

### CAN-TEL-FR-002 — Periodic scheduling

The default periods shall be:

| Frame | Period |
|---|---:|
| Status | 100 ms |
| Analog | 500 ms |
| Diagnostic | 1000 ms |

Periodic scheduling shall use `HAL_GetTick()` and unsigned elapsed-time
arithmetic. Periods are fixed compile-time protocol defaults in this phase.

### CAN-TEL-FR-003 — Status frame

The status frame shall use standard CAN ID `0x241`, DLC 8, and this payload:

| Byte | Meaning |
|---:|---|
| 0 | Protocol version |
| 1 | Status rolling counter |
| 2 | Stable protocol state code |
| 3 | Stable protocol fault code |
| 4 | PWM channel 0 requested duty percent |
| 5 | PWM channel 0 applied duty percent |
| 6 | Status flags |
| 7 | Active lease remaining time in 10 ms units |

An active lease shall use ceiling division for byte 7 so a nonzero remaining
duration below 10 ms is encoded as 1. The value shall saturate at 255. An
inactive lease shall encode zero.

Status flags are frozen as:

| Bit | Meaning |
|---:|---|
| 0 | Complete PWM bank ready |
| 1 | Physical controlled output currently enabled |
| 2 | Remote-control lease active |
| 3 | Analog measurement valid |
| 4 | CAN error-warning active |
| 5 | CAN error-passive active |
| 6 | CAN bus-off active or observed since initialization |
| 7 | Independent-watchdog reset detected at boot |

### CAN-TEL-FR-004 — Analog frame

The analog frame shall use standard CAN ID `0x261`, DLC 8, and this payload:

| Byte | Meaning |
|---:|---|
| 0 | Protocol version |
| 1 | Analog rolling counter |
| 2 | Filtered ADC raw value, low byte |
| 3 | Filtered ADC raw value, high byte |
| 4 | Voltage in mV, low byte |
| 5 | Voltage in mV, high byte |
| 6 | Stable analog range code |
| 7 | Analog quality flags |

All multi-byte values shall be little-endian. Voltage shall saturate at
`UINT16_MAX` before encoding.

Range codes are `NORMAL=0x00`, `UNDER_RANGE=0x01`, `OVER_RANGE=0x02`,
`NOT_VALID=0x03`, and `UNKNOWN=0xFF`. Quality bit 0 means measurement valid,
bit 1 means the moving-average filter is initialized, bit 2 means a confirmed
under-range condition, and bit 3 means a confirmed over-range condition.

### CAN-TEL-FR-005 — Diagnostic frame

The diagnostic frame shall use standard CAN ID `0x2A1`, DLC 8, and this
payload:

| Byte | Meaning |
|---:|---|
| 0 | Protocol version |
| 1 | Diagnostic rolling counter |
| 2 | CAN receive error counter (REC) |
| 3 | CAN transmit error counter (TEC) |
| 4 | Rejected protocol-request count, low byte |
| 5 | Rejected protocol-request count, high byte |
| 6 | Duplicate request count, saturated at 255 |
| 7 | Diagnostic flags |

The rejected count shall saturate at `UINT16_MAX`. Diagnostic bits are:

| Bit | Meaning |
|---:|---|
| 0 | CAN hardware ready |
| 1 | CAN protocol ready |
| 2 | Remote-control lease active |
| 3 | A communication timeout has occurred |
| 4 | A protocol response transmit failure has occurred |
| 5 | An invalid or rejected protocol request has occurred |
| 6 | A duplicate conflict has occurred |
| 7 | An internal protocol error has occurred |

### CAN-TEL-FR-006 — Rolling counters

Each periodic frame type shall have an independent eight-bit rolling counter.
The counter placed in a frame is the current value; it increments only after
`CanService_Send()` accepts that frame and wraps naturally from 255 to 0.

### CAN-TEL-FR-007 — Fault-event sources

Fault-event telemetry shall report:

- New `FaultHistory` activation and clear records created after telemetry
  initialization
- CAN control-lease communication timeout observations
- A CAN bus-off entry observation
- An independent-watchdog reset detected at boot

Existing historical records shall not be replayed at telemetry initialization.
Current fault state remains visible in periodic status.

### CAN-TEL-FR-008 — Fault-event frame

The fault-event frame shall use standard CAN ID `0x281`, DLC 8, and:

| Byte | Meaning |
|---:|---|
| 0 | Protocol version |
| 1 | Telemetry fault-event sequence |
| 2 | Event type |
| 3 | Stable protocol fault code |
| 4 | Stable protocol state after the event |
| 5 | Uptime timestamp bits 7:0 |
| 6 | Uptime timestamp bits 15:8 |
| 7 | Uptime timestamp bits 23:16 |

Event types are `FAULT_ACTIVATED=0x01`, `FAULT_CLEARED=0x02`,
`COMMUNICATION_TIMEOUT=0x03`, `CAN_BUS_OFF=0x04`, and
`WATCHDOG_RESET_DETECTED=0x05`. The event sequence is assigned when the event
is accepted into the telemetry queue and wraps naturally.

### CAN-TEL-FR-009 — Bounded event queue

Fault events shall use a fixed eight-entry queue. A failed event transmission
shall be retried no more than three times with at least 10 ms between attempts.
After the retry limit, the event may be dropped and a saturating drop counter
shall increment. Queue overflow shall not block local fault handling.

### CAN-TEL-FR-010 — GET_ANALOG

`GET_ANALOG` (`0x32`) shall require request bytes 4 through 7 to be zero. A
successful response shall use byte 5 for voltage mV low, byte 6 for voltage mV
high, and byte 7 for the same analog quality flags defined for periodic analog
telemetry. An initializing measurement may be reported successfully with valid
bit zero; telemetry shall not invent a measurement-ready interlock.

### CAN-TEL-FR-011 — GET_DIAGNOSTICS pages

`GET_DIAGNOSTICS` (`0x33`) shall take its page number from request byte 4;
request bytes 5 through 7 shall be zero. A successful response shall echo the
page in byte 5. Except for page 13, bytes 6 and 7 shall contain one saturating
16-bit little-endian value:

| Page | Bytes 6–7 |
|---:|---|
| 0 | Received protocol requests |
| 1 | Accepted protocol requests |
| 2 | Rejected protocol requests |
| 3 | Duplicate requests |
| 4 | Duplicate conflicts |
| 5 | Protocol response transmit failures |
| 6 | Communication timeouts |
| 7 | Internal protocol errors |
| 8 | Successful CAN transmissions |
| 9 | Successful CAN receptions |
| 10 | CAN transmit-mailbox unavailable events |
| 11 | CAN HAL transmit failures |
| 12 | CAN HAL receive failures |

Page 13 shall return REC in byte 6 and TEC in byte 7. Page values above 13
shall return `INVALID_PARAMETER`.

### CAN-TEL-FR-012 — Query rate limiting

New, non-duplicate successful query attempts shall be limited globally by
opcode:

| Command | Maximum accepted rate | Minimum interval |
|---|---:|---:|
| GET_STATUS | 50 requests/s | 20 ms |
| GET_ANALOG | 20 requests/s | 50 ms |
| GET_DIAGNOSTICS | 10 requests/s | 100 ms |

The first valid query after initialization shall be accepted. A query inside
the interval shall return `RATE_LIMITED` and shall not change controller state.
Identical duplicate requests remain subject to duplicate-response replay and
shall not execute the rate limiter again.

### CAN-TEL-FR-013 — Transport diagnostics

`CanService` shall provide a read-only snapshot containing readiness, live REC
and TEC, live error-warning/error-passive/bus-off flags, latched bus-off
observation, and saturating transmit, receive, mailbox-unavailable, and
error-state-entry counters. No application module other than `CanService`
shall read bxCAN error registers directly.

### CAN-TEL-FR-014 — Response priority

Queued command responses shall have priority over telemetry. `CanTelemetry`
shall not attempt a send while `CanProtocol` reports pending responses. Raw and
protocol internal-loopback diagnostics shall also pause telemetry transmission
so diagnostic request/response timing remains deterministic; event collection
may continue while paused.

### CAN-TEL-FR-015 — Single receive owner

`CanDispatcher` shall remain the only caller of `CanService_TryReceive()`.
In internal-loopback mode it shall route telemetry echoes to
`CanTelemetry_HandleFrame()` before counting them as unhandled traffic.
Handling an echo shall update observation counters only and shall not change
controller state.

### CAN-TEL-FR-016 — Shared stable encoding

Periodic telemetry and request responses shall use one implementation of
internal-to-wire state, fault, range, status-flag, analog-quality, and
little-endian encoding rules. Internal enum values shall never be cast directly
onto the wire.

## Safety Requirements

### CAN-TEL-SR-001 — Observation only

Initialization, periodic publication, echo handling, query handling, UART
telemetry reporting, and default diagnostics shall not enter RUNNING, clear a
fault, acquire a lease, or request nonzero PWM.

### CAN-TEL-SR-002 — Local handling independent of telemetry

A telemetry queue, mailbox, or transmission failure shall not delay a local
fault transition, lease-timeout safe-off, interlock response, output update, or
watchdog refresh. Fault events are best effort and are not safety actions.

### CAN-TEL-SR-003 — Bus-off safe control invalidation

When a new CAN bus-off entry is observed while a control lease is active, the
protocol shall invalidate the lease, call `PwmControl_ForceSafeOff()`, and
request STANDBY if currently RUNNING. Recovery shall not restore ownership,
RUNNING state, or the old PWM target.

### CAN-TEL-SR-004 — Safe diagnostic behavior

On-target telemetry diagnostics may inspect and report naturally generated
frames. They shall not inject a real fault, clear a real fault, enter RUNNING,
or set nonzero PWM. Fault-event injection and bus-error state tests require host
unit tests or controlled HIL.

## Timing and Resource Requirements

### CAN-TEL-TR-001 — Bounded work

`CanTelemetry_Process()` shall attempt at most one CAN transmission per call.
Fault-history scanning shall be bounded by `FAULT_HISTORY_CAPACITY`. All queues
and counters shall have compile-time bounds and no dynamic allocation.

### CAN-TEL-TR-002 — Non-blocking behavior

Telemetry and query rate limiting shall not use `HAL_Delay()`, busy waits, or
mailbox polling loops. An unavailable mailbox shall return control immediately.

### CAN-TEL-TR-003 — Periodic load budget

The nominal periodic rate is 13 frames/s. Using a conservative 160 bits per
complete standard 8-byte CAN frame, periodic telemetry consumes at most
2080 bit/s, or 0.416% of a 500 kbit/s bus. Event and command traffic are not
included in this nominal periodic budget.

### CAN-TEL-TR-004 — Saturation

Historical diagnostic counters shall saturate instead of wrapping. Rolling
frame counters and the fault-event sequence are explicitly allowed to wrap.

## Failure Behavior

| Condition | Required behavior |
|---|---|
| Dependency not ready | Telemetry init fails; no frame transmitted |
| Protocol response pending | Defer telemetry |
| Diagnostic active | Collect events but defer telemetry transmission |
| Mailbox unavailable | Skip periodic frame or retry bounded event; increment counter |
| Malformed telemetry echo | Claim assigned telemetry ID, count malformed frame, no state change |
| Unknown diagnostic page | Return `INVALID_PARAMETER` |
| Query rate exceeded | Return `RATE_LIMITED`; no state change |
| Fault queue full or retry exhausted | Count drop; never block local fault handling |
| CAN bus-off with active lease | Immediate local safe off, ownership invalid, no auto-resume |

## Interfaces

- `CanService`: raw non-blocking transport and bxCAN diagnostic ownership
- `CanDispatcher`: sole RX FIFO owner and telemetry-echo routing
- `CanProtocol`: request validation, queries, rate limiting, response priority,
  and stable state/fault encoding
- `CanTelemetry`: periodic scheduling, payload creation, event queue, echo
  observation, and telemetry diagnostics
- `CanControlLease`: active ownership, remaining time, timeout counters, and
  forced invalidation
- `FaultHistory`: chronological activation/clear event source
- `AnalogMonitor`: filtered raw, voltage, range, and readiness snapshot
- `PwmControl`: channel-0 protocol-compatible requested/applied values
- `OutputControl`: physical controlled-output enabled state
- `ResetDiagnostics`: boot reset cause
- `CommandHandler`: read-only UART telemetry snapshot

## Acceptance Criteria

1. Requirements, design, protocol document, implementation, and tests use the
   same four payload layouts and diagnostic pages.
2. `CAN_PROTOCOL_VERSION` remains `0x10` because this pre-release work is not a
   published compatibility change.
3. Static searches show `CanDispatcher` is the only
   `CanService_TryReceive()` caller.
4. Host tests cover payloads, periods, counters, queue/retry behavior, wraparound,
   response priority, rate limiting, malformed echoes, and bus-off safe-off.
5. `git diff --check` and a clean ARM GCC build pass without warnings.
6. Existing PWM host tests and all Phase 1/Phase 2 safe CAN diagnostics regress
   successfully.
7. When the intended NUCLEO-F446RE is identifiable, periodic frames are observed
   through internal loopback and real UART output is saved.
8. External CAN physical-layer claims remain explicitly unverified.

## Assumptions and Open Questions

- Protocol 1.0 intentionally reports only PWM compatibility channel 0.
- Analog measurement readiness is observational and is not added as a global
  RUN precondition.
- The prototype remains in CAN1 internal-loopback mode for this phase.
- Telemetry periods are compile-time defaults; future configuration requires a
  separately versioned requirement.
- Automatic bus-off recovery, restrictive filters, and physical-bus robustness
  remain Phase 5 work.
