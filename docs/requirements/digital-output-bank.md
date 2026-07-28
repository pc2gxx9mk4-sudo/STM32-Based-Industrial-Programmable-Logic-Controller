# Digital Output Bank Requirements

## Document Status

Status: IMPLEMENTED; SOFTWARE AND CURRENT-BOARD SAFE REGRESSION VERIFIED

Date: 2026-07-17

Target software: STM32F446RET6 bare-metal cooperative main loop

Target hardware profiles:

- Current NUCLEO-F446RE: one development `OUTPUT_ENABLE` GPIO on PB5.
- Future custom PCB: two protected 24 V low-side outputs controlled by PB6 and
  PB7, with PB5 as a global driver disable and PB4 as a common fault input.

## Problem Statement

The existing `OutputControl` owns one active-high PB5 GPIO and reevaluates it
only near the end of each normal main-loop iteration. PWM already has an
explicit immediate safe-off API, but a stop, fault, lease loss, or transition
out of RUNNING can leave the applied digital GPIO active until the later
`OutputControl_Process()` call.

The future controller requires two independent protected 24 V sinking outputs,
bounded diagnostic state, a common driver-fault path, and an immediate
all-channel shutdown operation. Reusable state management must be separated
from board-specific GPIO so the software can be host-tested before the custom
PCB exists.

## Sources of Authority

- [STM32F446xC/E datasheet DS10693 Rev 11](https://www.st.com/resource/en/datasheet/stm32f446mc.pdf)
- [TI DRV8803 product page](https://www.ti.com/product/DRV8803)
- [TI DRV8803 datasheet Rev D](https://www.ti.com/lit/ds/symlink/drv8803.pdf)
- Existing `docs/io-plan.md` and `docs/io/stm32f446re-pin-audit.md`
- Existing immediate PWM safe-off and system-state requirements

## In Scope

- A pin-independent, fixed-capacity bank for one or two digital outputs.
- Separate requested and physically applied state per channel.
- Optional board callbacks for channel writes, global driver enable, and
  driver-fault observation.
- Explicit immediate all-channel safe-off that clears requested and applied
  states, disables the external driver first, and commands every channel off.
- Transactional rollback to all-off after a write or enable failure.
- Driver-fault and fault-read failure handling before output activation.
- Saturating diagnostics and bounded snapshots.
- Refactoring the current PB5 `OutputControl` into a one-channel adapter.
- Immediate output shutdown from stop, critical-fault, and other existing
  state-machine paths that leave RUNNING.
- A local `FAULT_OUTPUT_CONTROL` identifier mapped to the existing CAN protocol
  `INTERNAL_MONITOR` classification without changing protocol version or wire
  layouts.
- Read-only UART output diagnostics.
- Host tests and safe, zero-output current-board regression.

## Out of Scope

- Configuring PB4, PB6, or PB7 in CubeMX during this module.
- Driving a 24 V load from the NUCLEO board or directly from any MCU pin.
- Final connector current, fuse/PTC, TVS, bulk capacitance, clamp-energy,
  creepage, thermal, or wire-gauge values.
- Per-channel current measurement or per-channel fault identification.
- PWM operation on PB6/PB7 through TIM4.
- A new CAN command for individual digital-output actuation.
- Automatic target diagnostics that enter RUNNING or energize an output.
- Functional-safety, SIL, PL, or industrial compliance claims.

## Hardware Requirements

### DOUT-HR-001 — MCU allocation

The future custom PCB shall use PB6 for output command zero, PB7 for output
command one, PB5 for the global driver `nENBL` signal, and PB4 for the common
active-low `nFAULT` signal. The allocation shall remain unique in the LQFP64
pin plan.

### DOUT-HR-002 — Protected power interface

No load or 24 V field conductor shall connect directly to an STM32 pin. The
preliminary custom-PCB baseline shall use a TI DRV8803PWP protected low-side
driver, or a formally reviewed equivalent. Only channels one and two are used;
unused inputs are held inactive.

### DOUT-HR-003 — Preliminary operating target

The schematic target shall be nominal 24 V field power and no more than 500 mA
continuous current per populated output until connector, trace, ambient,
simultaneous-load, and thermal calculations approve another value. The driver
rating alone shall not be treated as the product output rating.

### DOUT-HR-004 — Reset-safe bias

PB6 and PB7 driver inputs shall have external pull-downs. PB5 shall have an
external pull-up that keeps DRV8803 `nENBL` high and all outputs disabled while
the MCU is reset, unpowered, or high impedance. Firmware enabling is active-low
only inside the board adapter.

### DOUT-HR-005 — Fault capture

DRV8803 `nFAULT` shall use a 3.3 V pull-up and PB4 falling-edge EXTI in the
future profile. The ISR shall only latch a volatile fault flag. This is needed
because overcurrent protection can automatically retry and produce a short
fault assertion that main-loop polling alone could miss.

### DOUT-HR-006 — Inductive load handling

The schematic shall provide the DRV8803 VCLAMP connection, local bypass and
bulk capacitance, and a reviewed supply-clamp/TVS energy path. Maximum coil
energy and permitted current decay shall be calculated before approving an
inductive load.

### DOUT-HR-007 — Wiring protection

The 24 V input and output paths shall include reviewed reverse-polarity,
transient, short-circuit, connector, and per-output wiring protection. The
DRV8803 overcurrent threshold protects the IC and does not replace a product
current rating or branch protection.

### DOUT-HR-008 — Shared field reference

The preliminary DRV8803 output stage is non-isolated and shares the controller
power reference. The PCB design shall document the field-return path and noise
partitioning. Galvanic output isolation remains an open system-level decision.

### DOUT-HR-009 — CubeMX ownership

GPIO and EXTI configuration remain owned by CubeMX. The user shall perform the
future PB4–PB7 generation from an exact checklist after the driver schematic
and board profile are frozen. Application code shall not call
`HAL_GPIO_Init()` for these pins.

## Functional Requirements

### DOUT-FR-001 — Fixed capacity

`DigitalOutputBank` shall support one or two configured outputs using static
storage and no heap allocation.

### DOUT-FR-002 — Explicit configuration

Initialization shall receive a channel-write callback, channel count, optional
global-enable callback, optional fault-read callback, and optional context.
Null required callbacks and counts outside one through two shall be rejected.

### DOUT-FR-003 — Safe initialization

Initialization shall copy the configuration, disable the global driver when
supported, command every configured channel inactive, and publish ready only
after every required operation succeeds. It shall attempt to restore all-off
after any partial failure.

### DOUT-FR-004 — Requested/applied separation

A valid set-request call shall modify only requested state. It shall not write
hardware. Applied state changes only in `Process()` or `ForceSafeOff()`.

### DOUT-FR-005 — Permission gating

Normal processing shall apply a nonzero request only while the caller states
that outputs are permitted. A false permission shall immediately clear all
requests and applied states and keep the driver disabled.

### DOUT-FR-006 — Ordered activation

When a global enable exists, channel command levels shall be prepared while the
driver is disabled and the driver shall be enabled only after all writes
succeed. A bank with no active requests shall leave the global driver disabled.

### DOUT-FR-007 — Transactional failure behavior

A channel-write or driver-enable failure shall attempt every bounded safe-off
operation, clear every requested/applied state, increment saturating failure
counters, and return failure. One failed channel shall never leave another
channel intentionally active.

### DOUT-FR-008 — Driver fault observation

When configured, normal processing shall sample the latched driver fault before
activation. An active fault or failed observation shall force all channels off
and return failure. Fault monitoring is unsupported, not invalid, in the
current development profile.

### DOUT-FR-009 — Snapshot

The bank shall expose configuration/readiness, count, requested and applied
states, global enable state, fault support/validity/activity, transition and
failure counters, safe-off count, and last safe-off reason.

### DOUT-FR-010 — Current-board adapter

The current `OutputControl` adapter shall configure exactly one active-high
channel on PB5 with no global-enable or driver-fault callback. It shall preserve
the existing behavior: PB5 is active only in RUNNING with no active fault.

### DOUT-FR-011 — Read-only diagnostic

UART command `o` shall print the bank snapshot. It shall not set a request,
enter RUNNING, clear a fault, or change a GPIO.

## Safety Requirements

### DOUT-SR-001 — Immediate safe-off API

`DigitalOutputBank_ForceSafeOff()` shall synchronously disable the global
driver first, clear requested and applied state, and command each configured
channel inactive before returning. It shall attempt all channels even after a
callback failure.

### DOUT-SR-002 — Immediate state-transition path

STOP, critical fault, lease timeout/release, CAN bus-off handling, and every
existing path that leaves RUNNING shall reach `OutputControl_ForceSafeOff()`
through the state machine without waiting for normal output processing.

### DOUT-SR-003 — Driver fault latch

A driver fault or fault-observation failure shall request
`FAULT_OUTPUT_CONTROL`, enter FAULT through `FaultManager`, and require a manual
clear after the driver-fault condition is valid and inactive. Firmware shall
not automatically re-enable after DRV8803 hardware retry.

### DOUT-SR-004 — Startup and invalid state

Before successful initialization, after a bank failure, during INITIALIZING,
STANDBY, or FAULT, and while any fault is active, all output states shall be
reported and commanded inactive.

### DOUT-SR-005 — Diagnostic safety

Automated target diagnostics shall remain read-only for digital outputs. Tests
that set a nonzero request, enter RUNNING, short an output, or drive a load are
HOST UNIT TEST REQUIRED or CONTROLLED HIL REQUIRED.

## Timing and Resource Requirements

- Immediate safe-off is bounded by one global-disable call and at most two
  channel-write calls.
- No delay, retry loop, heap allocation, or blocking wait is permitted.
- Normal processing occurs in the cooperative main loop.
- The future PB4 EXTI ISR only latches a flag and performs no GPIO writes,
  console output, fault-manager call, or state-machine transition.
- All historical counters saturate at `UINT32_MAX` in production.

## Failure Behavior

- Invalid configuration: initialization fails; no channel becomes ready.
- Partial initialization: global disable and every channel-off attempt still
  run; bank remains not ready.
- Invalid channel request: rejected without changing any channel.
- Write/enable failure: all-off rollback, not-ready diagnostic, controller
  fault request by the adapter.
- Driver fault/read failure: immediate all-off, latched controller fault, no
  automatic output restart.
- Output diagnostic formatting failure: report error; do not modify output.

## Acceptance Criteria

1. Requirements, design, implementation, and tests use the same two-channel
   maximum and fail-safe ordering.
2. The current board still uses only PB5 and preserves existing behavior.
3. PB4, PB6, and PB7 remain untouched in `.ioc` and generated GPIO code.
4. Stop and critical-fault host tests prove immediate digital-output and PWM
   safe-off in the state-transition call.
5. Host tests cover activation ordering, independent requests, permission
   loss, write/enable/fault failures, rollback, idempotence, snapshots, and
   saturation.
6. Existing 1,007 host assertions and CAN/PWM/input behavior regress cleanly.
7. Clean ARM build completes without warnings.
8. Current-board UART `o` reports one safe PB5 channel; target tests never
   enter RUNNING or energize the pin.
9. Future PB4–PB7 and 24 V tests remain explicitly HIL REQUIRED.

## Assumptions and Open Questions

- DRV8803PWP is a preliminary density- and availability-oriented baseline; a
  later schematic review may replace it if isolation, lower on-resistance,
  per-channel diagnostics, or a lower current limit is required.
- The final continuous current, ambient range, load mix, inductive energy,
  terminal category, field grounding, and output isolation policy are open.
- Common `nFAULT` identifies a driver-level failure but not the responsible
  output channel.
- Individual CAN/Modbus output commands are separate protocol modules.
