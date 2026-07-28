# Digital Input Bank Requirements

## Document Status

Status: IMPLEMENTED; SOFTWARE AND CURRENT-BOARD SAFE REGRESSION VERIFIED

Date: 2026-07-17

Target software: STM32F446RET6 bare-metal cooperative main loop

Target hardware profiles:

- Current NUCLEO-F446RE: one development interlock on PC13/B1.
- Future custom PCB: four protected 24 V inputs on PC0 through PC3.

## Problem Statement

The existing `SafetyInput` directly debounces one active-low GPIO on PC13. The
future controller requires four independent industrial digital inputs, with one
channel assigned dedicated interlock semantics. The reusable debounce and
diagnostic behavior must be separated from GPIO ownership so it can be fully
host-tested before the protected 24 V front end or custom PCB exists.

The current board does not expose the final PC0–PC3 input hardware. Firmware
must not read unconfigured future pins or claim physical 24 V input validation.

## Sources of Authority

- [STM32F446xC/E datasheet DS10693 Rev 11](https://www.st.com/resource/en/datasheet/stm32f446mc.pdf)
- [TI ISO121x isolated digital input receiver datasheet Rev G](https://www.ti.com/lit/ds/symlink/iso1211.pdf)
- Existing `docs/io-plan.md` and `docs/io/stm32f446re-pin-audit.md`
- Existing system safety requirements in `docs/requirements.md`

## In Scope

- A fixed-capacity, pin-independent bank for one through four digital inputs.
- Per-channel active-high or active-low interpretation.
- Independently configurable activation and deactivation debounce intervals.
- Non-blocking sampling driven by an application-supplied tick value.
- Independent candidate, debounced, validity, transition, and failure state.
- Runtime read-failure invalidation and stable recovery behavior.
- Saturating diagnostic counters and tick-wraparound correctness.
- Refactoring the current PC13 `SafetyInput` to use channel zero of the bank.
- Fail-safe interlock behavior when the bank is unavailable or channel zero is
  invalid.
- Read-only UART diagnostics for the configured input bank.
- Host tests for four-channel behavior and the current safety adapter.

## Out of Scope

- Configuring PC0–PC3 in CubeMX during this module.
- Driving 24 V directly into any MCU pin.
- Final input resistor, capacitor, TVS, connector, shield, or field-ground
  values.
- Pulse counting, frequency measurement, encoder capture, or interrupt-based
  high-speed input processing.
- CAN or Modbus exposure of all digital input states.
- Automatic fault clearing, automatic RUN entry, or target diagnostics that
  activate the real safety fault.
- A functional-safety or SIL/PL certification claim.

## Hardware Requirements

### DIN-HR-001 — MCU allocation

The future custom PCB shall use PC0 for digital input zero/interlock and PC1,
PC2, and PC3 for general digital inputs one through three. The allocation shall
not conflict with ADC, CAN, PWM, USART, SPI, SWD, oscillator, boot, or reset
functions in the frozen LQFP64 plan.

### DIN-HR-002 — Protected field interface

No 24 V field signal shall connect directly to an STM32 pin. The preliminary
custom-PCB baseline shall use two TI ISO1212 dual-channel isolated digital input
receivers, or a formally reviewed equivalent, for four inputs.

### DIN-HR-003 — Input class

The final schematic shall select one IEC 61131-2 Type 1, Type 2, or Type 3 input
characteristic and calculate each channel's sense, threshold, and filter
components from the selected receiver datasheet. The type is not guessed in
firmware.

### DIN-HR-004 — Defined logic during reset

PC0–PC3 shall have external controller-side bias so the MCU never observes a
floating receiver output during reset, receiver disable, or unpowered
conditions. The dedicated interlock path shall map its defined loss-of-signal
level to the firmware active/trip state.

### DIN-HR-005 — Dedicated interlock semantics

The preliminary future-PCB policy shall interpret interlock channel zero as
active-low: a healthy, energized field loop produces a logic high, while an
open loop, loss of receiver drive, or logic low produces an interlock-active
condition. This is a fail-safe prototype policy, not a certified safety
function.

### DIN-HR-006 — General input semantics

Future channels one through three shall initially use active-high application
semantics. Their exact field sourcing/sinking configuration remains a
schematic-level decision.

### DIN-HR-007 — CubeMX ownership

GPIO mode and pull configuration remain owned by CubeMX. The user shall perform
future PC0–PC3 configuration and generation after receiving exact instructions.
Application code shall not hand-configure these pins.

## Functional Requirements

### DIN-FR-001 — Fixed capacity

`DigitalInputBank` shall support one through four configured channels using
static storage and no heap allocation.

### DIN-FR-002 — Explicit configuration

Initialization shall receive a read callback, optional callback context,
channel count, per-channel polarity, and per-channel activation/deactivation
debounce intervals. Null callbacks, invalid counts, invalid polarity, zero
intervals, or intervals greater than 60000 ms shall be rejected.

### DIN-FR-003 — Initial sampling

Initialization shall sample every configured channel. A failed initial sample
shall make initialization fail. A successful initial sample establishes a
valid raw candidate, while the debounced application state begins inactive and
requires the full activation interval before becoming active.

### DIN-FR-004 — Independent debounce

Each channel shall own its candidate state and candidate-start tick. A raw
transition shall restart only that channel's interval. Other channels shall
continue processing in the same call.

### DIN-FR-005 — Asymmetric timing

Activation shall use the configured activation interval and deactivation shall
use the configured deactivation interval. State changes occur at or after the
exact interval boundary.

### DIN-FR-006 — Sampling failure

A runtime callback failure shall immediately mark only that channel invalid,
increment its saturating failure counter, and begin no state transition.

### DIN-FR-007 — Stable recovery

After a failed sample, a channel shall remain invalid until successful samples
hold one interpreted state continuously for its applicable debounce interval.
Recovery shall then publish the recovered debounced state and increment a
saturating recovery counter.

### DIN-FR-008 — Snapshot

The bank shall expose initialized state, configured count, per-channel raw
level, interpreted raw state, candidate state, debounced state, validity,
activation/deactivation counts, read-failure counts, and recovery counts.

### DIN-FR-009 — Development adapter

The current `SafetyInput` adapter shall configure exactly one bank channel from
PC13/B1, active-low, with 30 ms activation and 30 ms deactivation debounce.
No PC0–PC3 access shall be compiled into the current profile.

### DIN-FR-010 — Diagnostic command

UART command `i` shall print a read-only snapshot. It shall not inject a level,
clear a fault, enter RUNNING, or change output state.

## Safety Requirements

### DIN-SR-001 — Fail-safe unavailable state

`SafetyInput_IsActive()` shall return true when its adapter is uninitialized,
the bank snapshot is unavailable, or interlock channel zero is invalid.

### DIN-SR-002 — Fault activation

When the interlock is debounced active or becomes invalid at runtime,
`SafetyInput` shall request `FAULT_SAFETY_INPUT` through `FaultManager`. It shall
not directly modify the system state.

### DIN-SR-003 — Latched behavior

Releasing or recovering the input shall not clear the fault. A fault-clear
request remains permitted only after the interlock channel is valid and
debounced inactive.

### DIN-SR-004 — Immediate output consequence

Accepted safety-fault activation shall continue through FaultManager and the
state machine to `PwmControl_ForceSafeOff()`. The input module shall not wait
for a normal PWM ramp or a later output update.

### DIN-SR-005 — No diagnostic actuation

Default automated target diagnostics shall not press, simulate, override, or
clear the real interlock input. Active-level testing requires manual or
controlled HIL execution.

## Timing and Resource Requirements

- Current development debounce: 30 ms activation and 30 ms deactivation.
- Configurable interval range: 1 through 60000 ms.
- One read attempt per configured channel per process call.
- Maximum four callback invocations per main-loop iteration.
- Tick comparison uses unsigned subtraction across `HAL_GetTick()` wraparound.
- No `HAL_Delay()`, busy waiting, heap allocation, or ISR business logic.

## Failure Behavior

- Invalid configuration: initialization fails; adapter reports active fail-safe.
- Initial read failure: initialization fails; no partial bank becomes ready.
- Runtime failure on interlock: invalid and fail-safe active immediately.
- Runtime failure on a general channel: that channel becomes invalid; other
  channels continue.
- Bouncing signal: no debounced transition until one value is continuously
  stable for the selected interval.
- Counter overflow attempt: counter remains at `UINT32_MAX` in production.

## Acceptance Criteria

1. Requirements, design, implementation, and tests use the same four-channel
   maximum, polarity model, debounce boundaries, and invalid-state behavior.
2. The current board still uses only PC13 and preserves existing 30 ms behavior.
3. PC0–PC3 remain untouched in `.ioc` and generated GPIO code.
4. Host tests cover four-channel independence, polarity, bounce, asymmetric
   timing, failure recovery, saturation, and tick wraparound.
5. Host safety-adapter tests prove fault activation, latching, release, and
   fail-safe behavior without target actuation.
6. Existing PWM, CAN service, CAN protocol, and telemetry suites pass.
7. Clean ARM build completes without warnings.
8. Safe target startup and read-only `i` output pass on the current board.
9. 24 V and PC0–PC3 cases remain HIL REQUIRED until custom hardware exists.

## Assumptions and Open Questions

- Two ISO1212 devices are a preliminary density-oriented baseline. A later
  schematic review may select ISO1211 per channel if channel-to-channel
  isolation is required.
- IEC 61131-2 input type, sourcing/sinking policy, surge category, connector,
  field common, and wetting/wire-diagnostic current remain open.
- The dedicated interlock improves local fail-safe behavior but is not a
  certified emergency-stop or machinery-safety subsystem.
- Future input telemetry and Modbus mapping are separate modules.
