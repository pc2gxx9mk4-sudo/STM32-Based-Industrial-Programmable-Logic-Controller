# Physical Maintenance Authorization Design

## Architecture Position

```text
future CubeMX PC13 input adapter (active-low)
  -> raw service request
  -> MaintenanceAuthorization
       -> immediate run inhibit
       -> immediate safe-STANDBY callback when needed
       -> debounce + 2 s qualification
       -> 300 s bounded authorization
  -> FirmwareUpdateCoordinator authorization callback

CAN RUN / UART RUN
  -> maintenance run-inhibit gate
  -> existing fault/safety/state/lease gates
```

The current NUCLEO binds no input and initializes the module with
`input_available=false`. It therefore remains diagnostically available but
cannot authorize or inhibit operation. No current GPIO ownership changes.

## Ownership and Public API

`MaintenanceAuthorization` is the sole owner of physical maintenance timing
and the authorization boolean. `FirmwareUpdateCoordinator` observes it through
one read-only callback. Command paths observe only the run-inhibit query.

The target configuration contains:

- whether a reviewed input adapter exists;
- debounce, hold, and authorization-window durations;
- one immediate safe-STANDBY callback and opaque context.

The per-loop sample contains the raw physical request plus cached state,
fault, output, lease, update-stack, update-session, and watchdog observations.
The module never calls those owners directly, which makes all policy paths
host-testable without target peripherals.

## State Machine

```text
DISABLED -- reviewed input exists --> LOCKED
LOCKED -- raw asserted -----------> DEBOUNCING
DEBOUNCING -- 50 ms asserted -----> QUALIFYING
QUALIFYING -- 2 s all healthy ----> AUTHORIZED
AUTHORIZED -- session completed --> WAIT_RELEASE
AUTHORIZED -- timeout/unsafe -----> WAIT_RELEASE
WAIT_RELEASE -- raw released -----> LOCKED
```

Any raw asserted sample sets run-inhibit before other processing. If the sample
is not already safe STANDBY, one callback request immediately clears PWM and
digital-output state and submits STOP when RUNNING. Callback failure enters
`WAIT_RELEASE`; no authorization is possible until release.

While QUALIFYING, a failed readiness condition resets the hold-start marker but
does not remove the run inhibit. When all conditions become valid again, a new
full 2,000 ms interval begins. This avoids both unsafe authorization and an
unnecessary requirement to release the button after an ordinary readiness
delay.

AUTHORIZED is latched so the operator can release the button during transfer.
The module retains run-inhibit until revocation. It records whether an update
session was ever active; the first later inactive observation revokes the
window. Explicit revoke and unsafe observations follow the same terminal path.

## Call and Processing Order

Initialization:

```text
state/fault/output/PWM
-> MaintenanceAuthorization_Init
-> FirmwareUpdateCoordinator_Init(callback = IsAuthorized)
-> CAN protocol/update transport
```

Main loop:

```text
safety/analog observation
-> build maintenance sample
-> MaintenanceAuthorization_Process
-> Modbus/CAN/UART command processing
-> output safe enforcement
-> update coordinator/storage work
```

The future physical adapter reads only the already generated PC13 input. The
user must first move the interlock to PC0 and generate PC0–PC3 plus PC13 in
CubeMX. Until those generated symbols exist, the direct adapter remains
compile-time unavailable and no placeholder GPIO read is introduced.

## Safe-Standby Target Callback

The callback performs, in order:

1. `PwmControl_ForceSafeOff()`;
2. `OutputControl_ForceSafeOff(OUTPUT_CONTROL_SAFE_OFF_MAINTENANCE)`;
3. when currently RUNNING, submit `SYSTEM_EVENT_STOP_REQUEST`;
4. verify not RUNNING and both output snapshots are safe.

The callback does not clear any fault or lease. Authorization separately
requires an inactive CAN lease, so remote ownership cannot survive into a
maintenance window.

## Concurrency, Bounds, and Diagnostics

All state lives in one static singleton and changes only in main context. The
future GPIO input is polled; no EXTI is required. Tick comparisons use unsigned
subtraction. Counters saturate, and snapshots contain no live peripheral read.

Stable diagnostics expose input availability/raw/debounced state, run inhibit,
authorization, qualification/window elapsed time, session observation, state,
result, and bounded counters. The existing `e` UART page adds this snapshot.

## Failure Handling

- Missing input: `DISABLED`, false authorization, false run inhibit.
- Safe-stop failure: authorization false, run inhibited until release.
- Unhealthy qualification: timer reset, no authorization.
- Unsafe authorized observation: immediate revoke and wait for release.
- Timeout: immediate revoke; coordinator sees false and follows its existing
  abort/authorization-loss behavior.
- Invalid configuration/sample: fail closed with stable result/counters.

## Rejected Alternatives

- A UART command or CAN token was rejected because it is not physical
  maintenance intent.
- Holding the button for the complete transfer was rejected because maximum
  classic-CAN stop-and-wait duration is operator- and adapter-dependent.
- A permanent latch until reset was rejected because it unnecessarily extends
  the update attack window.
- A new MAINTENANCE system state was rejected for protocol 1.0 because it would
  change published state encodings; STANDBY plus a central run inhibit is exact
  and backward compatible.
- Hand-editing PC13 GPIO setup was rejected because CubeMX pin ownership belongs
  to the user-generated custom-PCB profile.
