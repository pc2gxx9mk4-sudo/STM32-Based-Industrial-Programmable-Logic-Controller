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
