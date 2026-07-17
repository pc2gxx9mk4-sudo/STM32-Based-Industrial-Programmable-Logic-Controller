## System State Management

### SYS-STATE-001 Supported states

The controller shall support the following operating states:

* `INITIALIZING`: Hardware and application modules are being initialized.
* `STANDBY`: The controller is ready, but actuator outputs are disabled.
* `RUNNING`: Normal control operation is active.
* `FAULT`: A safety-related fault is active and actuator outputs must remain disabled.

### SYS-STATE-002 Startup behavior

After reset, the controller shall enter `INITIALIZING`.

If initialization completes successfully, the controller shall transition to `STANDBY`.

The controller shall not enter `RUNNING` directly after reset.

### SYS-STATE-003 Run command

A valid run command may transition the controller from `STANDBY` to `RUNNING`.

Run commands received in any other state shall be rejected.

### SYS-STATE-004 Stop command

A valid stop command shall transition the controller from `RUNNING` to `STANDBY`.

A stop command received in `STANDBY` shall not change the state.

### SYS-STATE-005 Fault behavior

A critical fault shall transition the controller from any operating state to `FAULT`.

While in `FAULT`, actuator outputs shall remain disabled.

The controller shall not transition directly from `FAULT` to `RUNNING`.

### State transition table

| Current state | Event                   | Next state |
| ------------- | ----------------------- | ---------- |
| INITIALIZING  | Initialization complete | STANDBY    |
| STANDBY       | Run command             | RUNNING    |
| RUNNING       | Stop command            | STANDBY    |
| INITIALIZING  | Critical fault          | FAULT      |
| STANDBY       | Critical fault          | FAULT      |
| RUNNING       | Critical fault          | FAULT      |
| FAULT         | Fault cleared           | STANDBY    |

## Status Indicator

### SYS-LED-001 Hardware ownership

The board status LED shall be controlled exclusively by the
`StatusIndicator` module.

No other application module shall directly modify the status LED GPIO.

### SYS-LED-002 State indication

The status LED shall indicate the current controller state as follows:

| System state | LED behavior |
|---|---|
| INITIALIZING | Toggle every 250 ms |
| STANDBY | Toggle every 1000 ms |
| RUNNING | Continuously on |
| FAULT | Toggle every 200 ms |

### SYS-LED-003 Non-blocking operation

LED timing shall use the system tick and shall not use blocking delays.

### SYS-LED-004 Safe default

If an unknown or invalid state is detected, the LED shall use the
FAULT indication pattern.

## Fault Management

### SYS-FAULT-001 Fault ownership

The `FaultManager` module shall own the controller's active fault state.

Other application modules shall not directly set or clear the active fault record.

### SYS-FAULT-002 Supported initial fault

The first implementation shall support the following fault:

* `FAULT_DIAGNOSTIC_TEST`: A manually injected critical fault used to verify system fault behavior.

Additional hardware faults, including overcurrent and overtemperature, shall be added after the required sensors are available.

### SYS-FAULT-003 Critical fault activation

When a critical fault is activated, the `FaultManager` shall:

1. Store the active fault identifier.
2. Submit `SYSTEM_EVENT_CRITICAL_FAULT` to the system state machine.
3. Cause the controller to enter `SYSTEM_STATE_FAULT`.
4. Prevent the controller from entering `SYSTEM_STATE_RUNNING`.

### SYS-FAULT-004 Fault clearing

A fault-clear request shall only succeed when an active fault exists.

After the active fault is cleared, the `FaultManager` shall submit `SYSTEM_EVENT_FAULT_CLEARED`.

The controller shall transition from `FAULT` to `STANDBY`.

The controller shall not transition directly from `FAULT` to `RUNNING`.

### SYS-FAULT-005 Diagnostic fault injection

The diagnostic console shall support:

* `f`: Inject the diagnostic critical fault.
* `c`: Clear the active fault.
* `p`: Display the current system state.
* `d`: Display the active fault.

Diagnostic fault injection shall use the same `FaultManager` interface that future hardware fault detectors will use.

### SYS-FAULT-006 Safe behavior

If fault activation succeeds but the state machine does not enter `FAULT`, the condition shall be treated as an internal software error.

The controller shall never report a cleared or normal condition while a critical fault remains active.

### Fault transition table

| Current state | Command/event        | Expected result  |
| ------------- | -------------------- | ---------------- |
| STANDBY       | Inject fault         | Enter FAULT      |
| RUNNING       | Inject fault         | Enter FAULT      |
| FAULT         | Run request          | Request rejected |
| FAULT         | Clear fault          | Enter STANDBY    |
| STANDBY       | Clear fault          | Request rejected |
| FAULT         | Inject another fault | Request rejected |

## Digital Output Bank

The complete two-channel protected digital-output requirements, immediate
safe-off behavior, future DRV8803 interface, and verification matrix are
controlled by:

- `docs/requirements/digital-output-bank.md`
- `docs/design/digital-output-bank.md`
- `docs/test-plans/digital-output-bank-test-plan.md`

The legacy state and fault requirements in this file remain applicable. In a
conflict, the newer module document provides the detailed output-bank behavior
without weakening the system-level fail-safe requirements.

## Watchdog and Reset Diagnostics Requirements

### SYS-WDG-001 — Hardware watchdog

The controller shall use the STM32 Independent Watchdog (IWDG) to recover
from software execution failures.

Once enabled, the hardware watchdog shall remain enabled until the MCU resets.

### SYS-WDG-002 — Centralized ownership

A dedicated `WatchdogManager` module shall own watchdog initialization and
refresh operations.

Other application modules shall not directly access or refresh the IWDG.

### SYS-WDG-003 — Non-blocking refresh

The watchdog shall be refreshed from the normal application execution path
without using blocking delays.

The initial implementation shall treat successful execution of the main
application loop as the system-health indication.

If a future execution-architecture review approves FreeRTOS, every critical
task shall report health before watchdog refresh. FreeRTOS is not part of the
currently approved roadmap.

### SYS-WDG-004 — Timeout behavior

The initial watchdog timeout shall be approximately two seconds.

If the application does not refresh the watchdog before the timeout expires,
the MCU shall reset automatically.

### SYS-WDG-005 — Diagnostic reset injection

The diagnostic command interface shall provide a test command that intentionally
stops watchdog refresh.

This command shall be used only for development and hardware verification.

After the command is accepted, the controller shall not disable the watchdog
or cancel the pending reset.

### SYS-RESET-001 — Reset cause capture

The controller shall capture the STM32 reset-cause flags during startup before
the flags are cleared.

The captured reset reason shall remain available to the application after
startup initialization is complete.

### SYS-RESET-002 — Supported reset reasons

The initial implementation shall distinguish at least:

- Power-on or brownout reset
- Pin reset
- Software reset
- Independent watchdog reset
- Unknown reset

### SYS-RESET-003 — Startup diagnostics

The UART diagnostic interface shall report the captured reset reason during
startup.

Example:

`RESET_CAUSE: INDEPENDENT_WATCHDOG`

### SYS-RESET-004 — Reset flag clearing

Hardware reset-cause flags shall be cleared only after they have been captured.

Clearing the hardware flags shall not erase the reset reason stored by the
diagnostic module.

### SYS-RESET-005 — Fail-safe reporting

If multiple reset flags are present or the reset reason cannot be uniquely
identified, the system shall report a conservative diagnostic result rather
than silently reporting a normal power-on reset.

## Safety Input Requirements

The requirements in this legacy section describe the current PC13 development
adapter. The reusable one-to-four-channel bank, future PC0–PC3 profile, sampling
validity, and isolated 24 V front-end requirements are defined in
`docs/requirements/digital-input-bank.md`.

### SYS-SAFE-001 — Hardware safety input

The controller shall use one digital GPIO input to simulate an external
industrial safety or interlock signal.

The initial hardware implementation shall use the NUCLEO-F446RE user button.

### SYS-SAFE-002 — Centralized ownership

A dedicated `SafetyInput` module shall own GPIO sampling, input debouncing,
and interpretation of the configured active level.

Other application modules shall not directly interpret the safety-input GPIO.

### SYS-SAFE-003 — Non-blocking debounce

The safety input shall use a non-blocking debounce algorithm based on
`HAL_GetTick()`.

The implementation shall not use `HAL_Delay()` or block execution of the
main application loop.

The initial debounce interval shall be 30 milliseconds.

### SYS-SAFE-004 — Fault activation

When the safety input remains active for the complete debounce interval,
the `SafetyInput` module shall activate `FAULT_SAFETY_INPUT` through
`FaultManager`.

The safety-input module shall not directly modify the system state.

### SYS-SAFE-005 — Latched fault behavior

After activation, the safety-input fault shall remain latched even after
the physical input is released.

The controller shall remain in `SYSTEM_STATE_FAULT` until the fault is
explicitly cleared.

### SYS-SAFE-006 — Active-input protection

While the debounced safety input remains physically active, the controller
shall not be permitted to remain in STANDBY or enter RUNNING.

If a fault-clear request occurs while the safety input is still active,
the safety-input fault shall be reasserted before a RUN request can be accepted.

### SYS-SAFE-007 — Startup behavior

The safety input shall be initialized before normal operating commands are
accepted.

If the input is active during startup, the controller shall enter the FAULT
state after the debounce interval.

### SYS-SAFE-008 — Diagnostic visibility

The UART diagnostic interface shall report the active fault as:

`FAULT: SAFETY_INPUT`

### SYS-SAFE-009 — Watchdog compatibility

Safety-input sampling and debounce processing shall remain non-blocking so
that normal watchdog supervision continues during both normal and fault states.

## Fault History Requirements

### SYS-HIST-001 — Accepted event recording

The controller shall record every successfully accepted fault activation and
fault-clear event.

Rejected activation or clear requests shall not create history records.

### SYS-HIST-002 — Centralized ownership

A dedicated `FaultHistory` module shall own history storage, record insertion,
record retrieval, and history clearing.

Other application modules shall not directly modify the history buffer.

### SYS-HIST-003 — Record contents

Each fault-history record shall contain:

- A monotonically increasing sequence number
- System uptime in milliseconds
- Fault identifier
- Event type: activated or cleared
- System state after the event

A fault-clear record shall contain the identifier of the fault that was cleared,
not `FAULT_NONE`.

### SYS-HIST-004 — Deterministic RAM storage

The initial implementation shall use a fixed-size static RAM buffer containing
16 records.

The module shall not use dynamic memory allocation.

### SYS-HIST-005 — Ring-buffer behavior

When the history buffer becomes full, the newest record shall overwrite the
oldest record.

Records shall be retrieved in chronological order from oldest to newest.

### SYS-HIST-006 — Sequence numbering

Each accepted fault-history event shall receive a monotonically increasing
sequence number.

The sequence number shall continue increasing when old records are overwritten.

### SYS-HIST-007 — Timestamp behavior

The initial implementation shall use `HAL_GetTick()` as the event timestamp.

The timestamp represents system uptime rather than calendar time.

Unsigned timestamp arithmetic shall remain valid when the tick counter wraps.

### SYS-HIST-008 — FaultManager integration

`FaultManager` shall create an activation record only after a fault and its
associated state transition have been successfully accepted.

`FaultManager` shall create a clear record only after the active fault has been
successfully cleared and the system has entered STANDBY.

### SYS-HIST-009 — Diagnostic commands

The UART diagnostic interface shall provide:

- `h` — display all stored fault-history records
- `x` — clear all fault-history records

Displayed records shall be ordered from oldest to newest.

Clearing the history shall not create a new history record.

### SYS-HIST-010 — Startup behavior

The initial RAM-based history shall be empty after MCU startup or reset.

Persistent history across reset or power loss is outside the scope of the
initial implementation.

### SYS-HIST-011 — Bounded execution

Record insertion and retrieval shall use bounded execution time.

Adding a history record shall not block the main application loop or prevent
normal watchdog refresh.

### SYS-HIST-012 — Future persistent-storage compatibility

The fault-history data model shall remain independent of a specific storage
device.

`FaultManager` shall not directly access SPI, Flash, EEPROM, or FRAM hardware.

A future PCB version may persist the same logical records through a separate
`PersistentStorage` interface backed by external SPI FRAM.

The initial implementation shall not require external storage hardware.

## Analog Monitoring Requirements

The detailed two-channel platform, stale behavior, current PA0 adapter, future
PA1 boundary, calibration model and test matrix are controlled by
`docs/requirements/analog-input-platform.md`. The legacy requirements below
remain the channel-zero compatibility baseline.

### SYS-ADC-001 — Monitored analog channel

The controller shall initially monitor one analog input channel through the
STM32 ADC peripheral.

The development-board implementation shall accept only voltages within the
MCU ADC input range.

A future PCB version may use an external analog front end to support industrial
signals such as 0–10 V or 4–20 mA.

### SYS-ADC-002 — Centralized ownership

A dedicated `AnalogMonitor` module shall own ADC sampling, filtering, scaling,
threshold evaluation, and analog fault activation.

Other application modules shall not directly interpret raw ADC values.

### SYS-ADC-003 — Non-blocking sampling

The analog input shall be sampled without using `HAL_Delay()`.

The initial implementation shall request one ADC sample every 10 milliseconds
from the normal application loop.

ADC processing shall not prevent watchdog refresh or UART command processing.

### SYS-ADC-004 — Raw and engineering values

The module shall retain:

- The latest raw ADC conversion value
- The latest filtered ADC value
- The calculated input voltage in millivolts

The initial voltage calculation shall assume a nominal 3300 mV ADC reference
and the configured ADC resolution.

### SYS-ADC-005 — Filtering

The initial implementation shall use a fixed-size moving average of 16 samples.

The filter shall use statically allocated memory and shall not use dynamic
memory allocation.

### SYS-ADC-006 — Prototype valid range

For the development-board prototype, the filtered input shall initially be
considered valid between:

- Low threshold: 500 mV
- High threshold: 2800 mV

These values are diagnostic prototype thresholds and are not final product
electrical limits.

### SYS-ADC-007 — Persistent threshold violation

A threshold violation shall remain continuously present for at least
100 milliseconds before an analog fault is activated.

A single noisy or abnormal sample shall not immediately activate a fault.

### SYS-ADC-008 — Analog fault identifiers

The fault manager shall support:

- `FAULT_ANALOG_UNDERVOLTAGE`
- `FAULT_ANALOG_OVERVOLTAGE`

The `AnalogMonitor` module shall activate faults only through `FaultManager`.

### SYS-ADC-009 — Latched fault behavior

An accepted analog fault shall remain latched after the input returns to its
valid range.

The fault shall require an explicit clear request.

### SYS-ADC-010 — Active-condition protection

If an analog fault is cleared while the filtered input is still outside its
valid range, the `AnalogMonitor` module shall reassert the applicable fault
before the controller can remain in RUNNING.

### SYS-ADC-011 — Startup behavior

The controller shall collect enough samples to initialize the moving-average
filter before evaluating analog fault thresholds.

Incomplete startup samples shall not be interpreted as a valid zero-voltage
measurement.

### SYS-ADC-012 — Diagnostic visibility

The UART diagnostic interface shall provide a command that reports:

- Raw ADC value
- Filtered ADC value
- Calculated input voltage in millivolts
- Current analog range status

Example:

`ANALOG: raw=2048 filtered=2012 voltage=1621mV status=NORMAL`

### SYS-ADC-013 — Deterministic execution

ADC sampling, filtering, and threshold evaluation shall have bounded execution
time and deterministic RAM usage.

### SYS-ADC-014 — Future PCB compatibility

The logical `AnalogMonitor` interface shall remain independent of the final
external analog-input circuit.

Future scaling, protection, calibration, or 4–20 mA conversion shall not require
changes to `FaultManager` or `SystemStateMachine`.
