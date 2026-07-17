## System State Machine Design

### Responsibility

The `SystemStateMachine` module owns the controller's current operating state.

No other module may directly modify the system state.

Other modules shall request state transitions by submitting events to the state machine.

### Event sources

* `CommandHandler` submits run and stop events.
* The initialization sequence submits the initialization-complete event.
* A future `FaultManager` module will submit critical-fault and fault-cleared events.

### Public interface

The module shall provide operations to:

* Initialize the state machine.
* Submit a state-transition event.
* Read the current state.
* Convert a state value to a diagnostic string.

### Dependency flow

```text
CommandHandler ───────┐
                      │
Initialization ───────┼──> SystemStateMachine
                      │
FaultManager ─────────┘
                              │
                              └──> Current system state
```

### Design rule

Only `SystemStateMachine` may update the internal state variable.

This prevents unrelated modules from creating invalid or unsafe state transitions.

## Execution Architecture

The approved model remains a cooperative bare-metal main loop. The mandatory
non-blocking rules and explicit FreeRTOS re-evaluation triggers are controlled
by `docs/decisions/execution-architecture.md`.

FreeRTOS is not part of the current roadmap and shall not be introduced inside
an individual module without a separate architecture review.

## Industrial Analog Input Platform

The two-channel software model, current PA0 adapter, future PA1 boundary,
calibration, freshness, hardware baseline and test matrix are controlled by:

- `docs/requirements/analog-input-platform.md`
- `docs/design/analog-input-platform.md`
- `docs/test-plans/analog-input-platform-test-plan.md`
- `docs/decisions/industrial-analog-front-end.md`
