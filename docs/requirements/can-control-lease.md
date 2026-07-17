# CAN Control Lease Requirements

## Document Control

| Item | Value |
|---|---|
| Module | CAN control lease and protected control commands |
| Protocol version | 1.0 (`0x10`) |
| Target | STM32F446RET6 on NUCLEO-F446RE |
| Status | Frozen for Phase 2 implementation |
| Date | 2026-07-16 |

## Problem Statement

The CAN application protocol needs one deterministic remote-control owner. A
lost supervisor, stale session, repeated CAN request, competing client, or
unavailable transmit mailbox must not leave the controller running with an
uncontrolled output or execute a state-changing request more than once.

## Scope

### In Scope

- Exclusive remote-control lease ownership
- ACQUIRE_CONTROL, KEEPALIVE, and RELEASE_CONTROL
- Session-token validation
- Lease expiration and local fail-safe handling
- Ownership enforcement for RUN, STANDBY, CLEAR_FAULT, and SET_PWM_DUTY
- Duplicate request replay and sequence-conflict rejection
- Response-queue preflight before state-changing execution
- Immediate PWM safe-off integration
- Safe internal-loopback diagnostic coverage for Phase 1 and Phase 2

### Out of Scope

- CAN authentication, encryption, or hostile-network replay protection
- Periodic telemetry, rate limiting, and bus-load scheduling
- CAN bus-off recovery
- External transceiver and physical-bus verification
- Automatic on-target diagnostics that enter RUNNING, clear a real fault, or
  request nonzero PWM
- Modbus RTU, persistent storage, and bootloader behavior

## Functional Requirements

### CAN-LEASE-FR-001 — Initialization

Initialization shall leave the lease module ready with no active owner, client
ID zero, session token zero, duration zero, and no pending expiration event.

Protocol initialization shall fail safely when `CanService` is not ready. It
shall not grant control, enter RUNNING, or change PWM to a nonzero value.

### CAN-LEASE-FR-002 — Duration limits

The accepted lease range shall be 100 through 5000 milliseconds inclusive. A
requested duration of zero shall select the 1000 ms default. Any other duration
outside the range shall return `INVALID_PARAMETER` and shall not grant control.

### CAN-LEASE-FR-003 — Exclusive acquisition

A nonzero client may acquire control only when no lease is active and no
unconsumed expiration event is pending. A competing client shall receive
`CONTROL_BUSY` while a lease is active.

### CAN-LEASE-FR-004 — Session token

Every successful acquisition shall return a nonzero session token. The token
shall change for each new grant until the eight-bit token space naturally
cycles, and token value zero shall never be issued. A token becomes invalid on
release, expiration, or reset.

The token coordinates protocol correctness; it is not a cryptographic
credential.

### CAN-LEASE-FR-005 — ACQUIRE_CONTROL request

The request shall use:

| Byte | Meaning |
|---:|---|
| 0 | Protocol version |
| 1 | Sequence |
| 2 | `ACQUIRE_CONTROL` (`0x10`) |
| 3 | Nonzero client ID |
| 4 | Reserved, must be zero |
| 5 | Requested duration in milliseconds, low byte |
| 6 | Requested duration in milliseconds, high byte |
| 7 | Reserved, must be zero |

The duration shall use little-endian encoding.

### CAN-LEASE-FR-006 — ACQUIRE_CONTROL response

The successful response layout is frozen for protocol 1.0 as:

| Byte | Meaning |
|---:|---|
| 0 | Protocol version |
| 1 | Echoed sequence |
| 2 | Echoed opcode |
| 3 | `OK` |
| 4 | Echoed client ID |
| 5 | Nonzero session token |
| 6 | Effective duration in milliseconds, low byte |
| 7 | Effective duration in milliseconds, high byte |

The effective duration shall use little-endian encoding and shall equal the
resolved lease duration.

### CAN-LEASE-FR-007 — KEEPALIVE

KEEPALIVE shall require the active client ID and session token. Bytes 5 through
7 of the request shall be zero. A valid KEEPALIVE shall renew the existing
lease using its originally accepted duration and shall not create a new token,
start the controller, clear a fault, or change PWM.

On success, response byte 5 shall contain the current token and bytes 6–7 shall
contain the remaining duration in milliseconds as a little-endian 16-bit value.

### CAN-LEASE-FR-008 — RELEASE_CONTROL

RELEASE_CONTROL shall require the active client ID and token. Request bytes 5
through 7 shall be zero. A valid release shall invalidate ownership and execute
the immediate safe-output path before reporting success. Response bytes 5
through 7 shall be zero.

### CAN-LEASE-FR-009 — Protected commands

RUN, STANDBY, CLEAR_FAULT, and SET_PWM_DUTY shall require an active lease owned
by the request client and token. Missing ownership shall return
`CONTROL_NOT_OWNED`. A correct client with an incorrect or zero token shall
return `INVALID_SESSION`.

### CAN-LEASE-FR-010 — RUN preconditions

RUN shall be accepted only when:

- The request owns the active lease.
- Reserved request bytes are zero.
- No active fault exists.
- The debounced safety input is inactive.
- The state machine is in STANDBY and accepts the transition.

The current global system requirements do not define an initializing analog
measurement as a universal RUN interlock. Therefore Phase 2 shall not reject
RUN solely because the analog moving-average filter has not yet become valid.
Confirmed analog under-range or over-range faults remain active faults and
shall prevent RUN. A future application profile may explicitly designate an
analog channel as a mandatory run-permission input.

### CAN-LEASE-FR-011 — STANDBY behavior

A valid STANDBY command shall immediately force PWM safe off. If the state is
RUNNING, it shall request the legal transition to STANDBY. STANDBY while already
in STANDBY may succeed without a state change. Other states shall return
`INVALID_STATE`.

On success, response byte 5 shall contain the resulting protocol state and
bytes 6–7 shall be zero.

### CAN-LEASE-FR-012 — CLEAR_FAULT behavior

CLEAR_FAULT shall use the public fault-manager API and shall succeed only when
an active fault exists and its clear condition is satisfied. It shall not enter
RUNNING. On success, response byte 5 shall contain the resulting protocol state,
byte 6 the resulting protocol fault code, and byte 7 zero.

### CAN-LEASE-FR-013 — SET_PWM_DUTY behavior

SET_PWM_DUTY shall accept an integer target from 0 through 100 percent from
request byte 5. Request bytes 6–7 shall be zero. The target shall be passed to
`PwmControl`; physical application remains subject to RUNNING state, fault
state, and normal non-blocking ramp behavior.

The successful response shall use:

| Byte | Meaning |
|---:|---|
| 5 | Reserved, zero |
| 6 | Accepted requested duty percent |
| 7 | Current applied duty percent |

### CAN-LEASE-FR-014 — Duplicate request replay

The protocol shall retain the most recently completed eligible full-length
request, its generated response, and a timestamp for 1000 ms. An identical
request from the same client with the same sequence shall not execute again and
shall queue the byte-identical cached response.

### CAN-LEASE-FR-015 — Sequence conflict

If the same client and sequence are reused with different request content while
the cache is active, the request shall not execute and shall return
`DUPLICATE_CONFLICT`. After cache expiry, the same sequence shall be treated as
a new request.

### CAN-LEASE-FR-016 — Response capacity before execution

A state-changing request shall not execute unless the bounded response queue
has capacity for its ACK or NACK. Queue exhaustion shall increment diagnostic
counters. It shall never be hidden by executing a command and silently losing
the response.

### CAN-LEASE-FR-017 — Single receive owner

`CanDispatcher` shall remain the only application module that calls
`CanService_TryReceive()`. Protocol and diagnostic modules shall receive frames
only through dispatcher callbacks.

### CAN-LEASE-FR-018 — Phase 1 preservation

The seven Phase 1 diagnostic cases—PING, GET_STATUS, invalid version, invalid
length, invalid client ID, unsupported command, and nonzero reserved field—shall
remain part of the complete protocol diagnostic suite.

## Safety Requirements

### CAN-LEASE-SR-001 — Immediate safe-off API

`PwmControl` shall provide a public `PwmControl_ForceSafeOff()` operation. In
one bounded call it shall:

- Set requested duty to zero.
- Set applied duty to zero.
- Set the timer compare register to zero when PWM hardware is initialized.
- Reset ramp timing so an old ramp schedule cannot resume output.

The operation shall not wait for a future ordinary `PwmControl_Process()` call.

### CAN-LEASE-SR-002 — Safe-off triggers

The immediate safe-off path shall execute on:

- Valid control release
- Lease expiration
- A transition out of RUNNING
- Critical fault handling

Release and expiration shall clear the requested target even when the
controller is already in STANDBY.

### CAN-LEASE-SR-003 — Timeout independence from CAN TX

Lease expiration shall cause local safe-off and RUNNING-to-STANDBY handling
even if CAN transmission is unavailable. No response, telemetry frame, or
supervisor acknowledgement may be required for local shutdown.

### CAN-LEASE-SR-004 — Expiration event consumption

Each detected expiration shall create at most one pending event. The protocol
shall consume and handle that event exactly once before a new acquisition may
succeed.

### CAN-LEASE-SR-004A — Forced communication invalidation

A locally observed CAN bus-off entry shall be able to invalidate an active
lease without a client command. Forced invalidation shall clear client ID,
session token, and active duration immediately. It shall be combined with the
same immediate PWM safe-off and STANDBY path used for communication loss, and
communication recovery shall not restore the old owner.

### CAN-LEASE-SR-005 — Diagnostic safety

The default on-target diagnostic shall begin only in STANDBY with no active
lease and both requested and applied PWM equal to zero. It shall not enter
RUNNING, clear a fault, or request nonzero PWM. Failure cleanup shall not release
ownership belonging to an unrelated client.

### CAN-LEASE-SR-006 — Fault clear conditions

A remote clear request shall never report success while the known physical
condition for the active fault remains asserted. Existing analog range checks
and the debounced safety interlock shall remain authoritative.

## Timing Requirements

### CAN-LEASE-TR-001 — Non-blocking execution

Lease, protocol, dispatcher, and diagnostic processing shall be non-blocking.
No runtime state machine may use `HAL_Delay()`.

### CAN-LEASE-TR-002 — Tick wraparound

Elapsed-time comparisons for lease expiration, duplicate-cache expiry,
diagnostic send timeouts, and response timeouts shall use unsigned subtraction
so behavior remains correct across `HAL_GetTick()` wraparound.

### CAN-LEASE-TR-003 — Bounded work

The dispatcher shall remove at most one CAN frame per main-loop iteration. The
protocol shall attempt at most one queued response transmission per processing
call. Queues, caches, and loops shall have compile-time bounds.

## Failure Behavior

| Condition | Required behavior |
|---|---|
| Protocol not initialized | Return `NOT_READY`; do not change state |
| Invalid duration | Return `INVALID_PARAMETER`; no lease |
| Competing client | Return `CONTROL_BUSY`; preserve owner |
| Missing lease | Return `CONTROL_NOT_OWNED`; no command execution |
| Wrong token | Return `INVALID_SESSION`; no command execution |
| Sequence conflict | Return `DUPLICATE_CONFLICT`; no command execution |
| Response queue full | Do not execute state-changing request; count failure |
| Lease timeout | Safe off locally, leave RUNNING, invalidate token |
| Safe state transition unexpectedly fails | Keep output forced off and count an internal error |
| Diagnostic failure with its own active lease | Release diagnostic-owned lease and remain safe |

## Interfaces

- `CanService`: non-blocking raw frame transport
- `CanDispatcher`: sole receive owner and frame routing
- `CanProtocol`: validation, duplicate handling, command dispatch, responses,
  expiration-event handling
- `CanControlLease`: exclusive lease state, token, timing, counters
- `SystemStateMachine`: legal state transitions
- `FaultManager`: active fault and clear authority
- `SafetyInput`: debounced interlock state
- `PwmControl`: requested/applied duty, ramp, immediate safe off
- `CanProtocolDiagnostic`: safe internal-loopback integration suite
- `CommandHandler`: UART start and result reporting only

## Resource Requirements

- No dynamic allocation
- Fixed-size four-frame protocol response queue
- One-entry duplicate cache with a complete request and response
- Fixed-width integer types
- Saturating diagnostic counters where historical evidence must not wrap
- Compile-time assertions for CAN frame length, queue bounds, and identifiers

## Acceptance Criteria

1. Protocol documentation and implementation use the authorized ACQUIRE_CONTROL
   layout exactly.
2. All seven Phase 1 safe diagnostic cases remain present.
3. The Phase 2 safe diagnostic verifies maximum and default acquisition,
   identical duplicate replay, sequence conflict, competing-client busy,
   invalid token, renewal, release, post-release rejection, below-minimum and
   above-maximum rejection, short acquisition, and timeout invalidation.
4. The complete default diagnostic never enters RUNNING or requests nonzero PWM.
5. Immediate safe-off behavior is implemented through a dedicated PWM API.
6. `CanDispatcher` is the only FIFO consumer.
7. `git diff --check` and a clean warning-free ARM GCC build pass.
8. Every executed test has saved actual output; unexecuted HIL/host cases are
   labeled accurately.
9. Work is committed on `feature/can-control-lease` and is not merged to `main`.

## Assumptions and Open Questions

- The prototype uses CAN1 internal loopback and a fixed node ID of 1.
- One-entry duplicate history is sufficient for protocol 1.0; a future
  multi-client or high-latency gateway profile may require a larger cache.
- Communication timeout is a diagnostic counter/event in Phase 2, not a new
  latched `FaultManager` fault.
- Whether a future analog channel becomes a mandatory RUN permission is an
  application-profile decision and remains open.
- CAN bus-off invalidation and recovery are deferred to the robustness phase.
