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
