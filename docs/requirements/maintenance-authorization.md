# Physical Maintenance Authorization Requirements

## Problem Statement

The firmware-update coordinator is intentionally initialized with an
authorization callback, but the current target adapter always returns false.
Production firmware needs a physical, time-bounded maintenance intent that
cannot coexist with RUNNING, active remote control, faults, or nonzero outputs.
The current NUCLEO uses PC13 as its development safety input, so this module
must remain unavailable on that profile until the user generates the custom-PCB
PC13 service-button configuration in CubeMX.

## Scope

In scope:

- pin-independent raw service-input debounce and hold qualification;
- immediate RUN inhibition and safe-STANDBY request on any asserted sample;
- a finite latched authorization window;
- automatic revocation on unsafe state, timeout, or update-session completion;
- integration with CAN RUN and UART diagnostic RUN gates;
- host fault injection, tick-wrap, saturation, and direct-profile diagnostics.

Out of scope:

- hand-written GPIO configuration or modification of generated GPIO files;
- remote, password, CAN-token, or UART-only maintenance authorization;
- permitting update from RUNNING or while any actuator command is nonzero;
- provisioning signing keys or factory boot metadata;
- claiming PC13 electrical behavior before the custom-PCB CubeMX profile and
  physical button circuit exist.

## Functional Requirements

| ID | Requirement |
|---|---|
| MAU-001 | The module shall accept raw physical input and safety/readiness observations through a pin-independent API. |
| MAU-002 | The current development profile shall declare the service input unavailable; authorization shall remain false and no GPIO shall be read by this module. |
| MAU-003 | A raw asserted service sample shall inhibit every subsequent RUN request in the same main-loop iteration. |
| MAU-004 | If the controller is RUNNING when the raw sample is asserted, the configured target callback shall immediately force PWM and digital outputs safe and request STANDBY. |
| MAU-005 | A service request shall debounce continuously for 50 ms before qualification. Deassertion during debounce shall return to locked idle. |
| MAU-006 | Authorization shall require 2,000 ms continuous debounced assertion while the controller is STANDBY, no fault is active, PWM and digital outputs are safe, CAN control ownership is inactive, the update stack is ready, and watchdog refresh is enabled. |
| MAU-007 | Any failed qualification observation shall reset the 2,000 ms interval without bypassing RUN inhibition while the physical request remains asserted. |
| MAU-008 | Successful qualification shall latch authorization for at most 300,000 ms; physical release after latching shall not interrupt an already-started bounded update. |
| MAU-009 | Authorization shall revoke immediately on RUNNING, fault, unsafe output, active CAN control ownership, update-stack loss, disabled watchdog refresh, explicit revoke, or safe-stop failure. |
| MAU-010 | Once an update session has been observed active, its subsequent inactive state shall revoke authorization. |
| MAU-011 | Timeout/revocation shall require a physical release before a new authorization can be qualified; a held button shall not automatically re-arm. |
| MAU-012 | `FirmwareUpdateCoordinator` shall use only `MaintenanceAuthorization_IsAuthorized()` for its target authorization decision. |
| MAU-013 | CAN and UART RUN paths shall reject while `MaintenanceAuthorization_IsRunInhibited()` is true. |
| MAU-014 | The module shall never enter RUNNING, clear a fault, acquire/release a CAN lease, program storage, or set a nonzero output. |
| MAU-015 | Initialization, state/result, timing, safe-stop, authorization, revocation, timeout, and rejection counters shall be exposed through a cached diagnostic snapshot. |

## Safety and Timing Requirements

| ID | Requirement |
|---|---|
| MAU-016 | Safe-stop shall use the existing immediate PWM and digital-output paths; it shall not wait for ordinary ramp or output processing. |
| MAU-017 | Authorization checks shall execute before CAN/UART command processing in every main-loop iteration. |
| MAU-018 | Debounce, qualification, and authorization timeout shall use unsigned tick subtraction and tolerate `HAL_GetTick()` wraparound. |
| MAU-019 | All counters shall saturate; the module shall use no heap, recursion, ISR business logic, or blocking delay. |
| MAU-020 | Loss or absence of the service input shall fail closed. Input assertion noise may conservatively stop RUNNING but shall never authorize an update early. |
| MAU-021 | The future service button shall be active-low at the MCU, use an external pull-up, and be configured only by user-generated CubeMX code after final schematic review. |

## Interfaces

- `MaintenanceAuthorization_Init()`
- `MaintenanceAuthorization_Process()`
- `MaintenanceAuthorization_IsAuthorized()`
- `MaintenanceAuthorization_IsRunInhibited()`
- `MaintenanceAuthorization_Revoke()`
- `MaintenanceAuthorization_GetSnapshot()`
- `MaintenanceAuthorization_StateToString()`
- `MaintenanceAuthorization_ResultToString()`

## Acceptance Criteria

- requirements, design, implementation, and test plan use the exact timing and
  fail-safe semantics above;
- host tests cover every state, unsafe input, safe-stop outcome, session end,
  exact time boundaries, tick wrap, and counter saturation;
- existing CAN protocol and firmware-update coordinator tests pass;
- direct and relocated application plus bootloader build cleanly;
- the current target reports input unavailable, authorization false, run
  inhibition false, and zero safe-stop/update activity;
- no CubeMX-generated file changes and no merge to `main` occur.

## Assumptions and Open Questions

- The final custom PCB uses PC0 for the dedicated interlock and PC13 only for
  the service button, as frozen in the pin plan.
- A future HIL determines whether 300 seconds is sufficient for maximum-image
  transfer over the selected external CAN adapter; changing it after release
  is a requirements change.
- The active-low button circuit, ESD protection, pull-up value, connector
  exposure, and tamper policy remain schematic-review items.
