# I/O and Multi-Channel PWM Allocation Requirements

## Document Status

Status: IMPLEMENTED; SOFTWARE VERIFIED; FINAL HARDWARE HIL OPEN

The pin allocation is still subject to STM32CubeMX conflict validation and
custom-PCB electrical review. It is not an authorization to order a PCB.

## Problem Statement

The prototype baseline exposed one PWM channel on TIM1 channel 1 at PA8. PA8 is
physically forced to ground on the current development board and must not be
driven with a nonzero PWM waveform. The baseline application also hard-coded
one timer handle and one channel, which prevented the controller from using the
additional PWM resources available on the STM32F446RET6.

The project needs a reviewed I/O allocation that:

- keeps the current damaged board electrically safe;
- supports useful PWM development before the custom PCB exists;
- reserves multiple synchronized PWM channels for the future PCB;
- allocates every previously unassigned product function;
- preserves CAN, diagnostic UART, SWD, analog inputs, RS-485, and storage;
- defines a CubeMX-owned boundary for all pin and timer configuration.

## In Scope

- STM32F446RET6 LQFP64 pin and peripheral allocation.
- A current-development-board PWM profile that does not configure PA8 as an
  output.
- A future-PCB profile with up to eight dedicated PWM outputs.
- Per-channel requested and applied duty state.
- Immediate safe-off behavior for every configured PWM channel.
- Preservation of the existing CAN protocol 1.0 single-channel command.
- Allocation of both analog inputs, four digital inputs, two digital outputs,
  CAN, RS-485, diagnostic UART, shared SPI storage, status/fault indicators,
  service input, SWD, SWO, reset, and boot strap.
- A user-executed STM32CubeMX configuration and code-generation step.
- Build, host-test, and controlled-HIL verification requirements.

## Out of Scope

- Hand-editing `.ioc`, generated GPIO, timer, MSP, or clock configuration.
- Changing the CAN protocol 1.0 wire layout.
- Automatic on-target tests that enter RUNNING or generate nonzero PWM.
- Final output-buffer, gate-driver, isolation, EMC, ESD, surge, or connector
  circuit design.
- Functional-safety certification.
- Selecting final PWM voltage levels or load-current ratings.
- Enabling advanced-timer BREAK inputs on the current board without a defined
  external electrical source and polarity.
- Approving the custom PCB for manufacture.

## Functional Requirements

### IO-PWM-FR-001 — Hardware profiles

The design shall distinguish at least these hardware profiles:

1. `NUCLEO_F446RE_DAMAGED_PA8`: the current development board, where PA8 is
   physically forced to ground.
2. `STM32F446RE_CUSTOM_PCB`: a future PCB containing a known-good
   STM32F446RET6.

The current profile shall never initialize or start a PWM channel on PA8.

### IO-PWM-FR-002 — Current-board PWM bank

The current-board profile shall use TIM8 with the following four channels:

| Logical channel | Timer channel | Pin |
|---:|---|---|
| 0 | TIM8_CH1 | PC6 |
| 1 | TIM8_CH2 | PC7 |
| 2 | TIM8_CH3 | PC8 |
| 3 | TIM8_CH4 | PC9 |

The four channels shall use independent compare values and a shared timer
frequency.

### IO-PWM-FR-003 — Future-PCB PWM banks

The future-PCB profile shall support two four-channel PWM banks:

| Bank | Logical channels | Timer | Pins |
|---|---:|---|---|
| A | 0–3 | TIM8_CH1–CH4 | PC6–PC9 |
| B | 4–7 | TIM1_CH1–CH4 | PA8–PA11 |

Each bank shall provide independent duty control per channel. All channels in
one timer bank shall share that timer's prescaler, counter mode, and period.

### IO-PWM-FR-004 — Frequency baseline

Both PWM banks shall default to edge-aligned, active-high PWM mode 1 at 20 kHz.
At the current 84 MHz timer clock, prescaler 0 and auto-reload value 4199 meet
this baseline.

Changing a bank frequency shall be treated as a bank-level operation and shall
not silently change only one channel.

### IO-PWM-FR-005 — Duty range

Every configured PWM channel shall accept an integer duty request from 0
through 100 percent. Requests outside the range or references to an unavailable
channel shall be rejected without changing any channel state.

### IO-PWM-FR-006 — Per-channel state

The PWM module shall maintain requested and applied duty values independently
for each configured channel. A request shall not physically energize a channel
unless the system state and fault conditions permit output.

### IO-PWM-FR-007 — Ramp behavior

Normal permitted duty changes shall retain the existing non-blocking ramp
baseline of one percent per 20 milliseconds. Each channel shall ramp toward its
own target without blocking the cooperative main loop.

### IO-PWM-FR-008 — Legacy CAN compatibility

CAN protocol 1.0 `SET_PWM_DUTY` shall continue to address logical PWM channel
0. Its request and response layout shall not change in this module.

Additional remotely addressable PWM channels require a future protocol design
and are not implied by this allocation.

### IO-PWM-FR-009 — Prototype digital output relocation

On the current board, PC7 shall be released for TIM8_CH2. The existing
`OUTPUT_ENABLE` prototype GPIO shall move to PB5, Arduino D4, while retaining
its generated label and active-high safe-output semantics.

### IO-PWM-FR-010 — Complete final-PCB allocation

The future-PCB allocation shall assign every required product function and
shall record alternate-function conflicts, power-domain constraints, and
reserved pins in `docs/io-plan.md`.

### IO-PWM-FR-011 — Shared storage bus

SPI FRAM and SPI NOR shall share SPI2 on PB13/PB14/PB15. Each device shall use
an independent active-low GPIO chip select. Device compatibility, maximum bus
frequency, and startup chip-select bias shall be verified before schematic
approval.

### IO-PWM-FR-012 — CubeMX ownership

Pin mux, GPIO mode, initial output levels, timer base configuration, PWM
channel configuration, and generated initialization code shall be changed only
through STM32CubeMX by the user. Application code may consume generated handles
and labels but shall not recreate GPIO alternate-function setup.

### IO-PWM-FR-013 — Manual UART channel selection

The UART diagnostic console shall default to logical PWM channel 0 and shall
provide an explicit command to select the next configured channel. Existing
manual duty commands shall apply only to the selected channel.

Channel selection shall not change requested duty, enter RUNNING, clear a
fault, or generate a waveform by itself. PWM status output shall report every
configured channel and the current manual selection.

## Safety Requirements

### IO-PWM-SR-001 — Safe startup

Every configured PWM compare register shall be zero before its channel is
started. Startup shall remain in STANDBY with requested and applied duty zero
for all channels.

### IO-PWM-SR-002 — Immediate all-channel safe-off

Release, lease timeout, fault activation, initialization failure, or a
transition out of RUNNING shall immediately perform all of the following for
every configured channel:

- requested duty equals zero;
- applied duty equals zero;
- hardware compare equals zero.

This path shall not wait for a later normal ramp-processing iteration.

### IO-PWM-SR-003 — Partial initialization failure

If any configured channel cannot be initialized or started safely, the PWM
module shall force every channel safe, report not-ready status, and reject
nonzero requests. It shall not leave a partially usable bank energized.

### IO-PWM-SR-004 — Damaged PA8 isolation

For the current board, TIM1 shall be disabled in CubeMX, PA8 shall not be
configured as an alternate-function output, and application code shall not
reference `htim1` as an active PWM resource.

No nonzero-output test may be run on the current firmware until this condition
has been confirmed from the generated diff and target state.

### IO-PWM-SR-005 — Output hardware boundary

MCU PWM pins shall not directly drive high-power loads or leave the custom PCB
as unprotected industrial outputs. Every externally accessible PWM signal
requires a reviewed buffer or driver stage, defined default-off behavior, and
appropriate protection.

### IO-PWM-SR-006 — Advanced-timer BREAK reservation

The future PCB shall reserve PA6 for TIM8_BKIN and PB12 for TIM1_BKIN. BREAK
inputs are defense in depth and do not replace software safe-off.

BREAK polarity, filtering, pull state, and source circuitry shall be defined
before those inputs are enabled. They shall remain disabled on the current
board while electrically undefined.

### IO-PWM-SR-007 — Diagnostics

Default on-target diagnostics shall remain in STANDBY, shall not clear a real
fault, and shall not set nonzero duty on any channel. Nonzero waveform tests
shall be marked HIL REQUIRED and shall use a no-load or current-limited setup.

### IO-PWM-SR-008 — VDDUSB-powered I/O

The custom PCB power design shall power and decouple VDDUSB as required by the
STM32F446 datasheet because PA11, PB14, and PB15 are used by the PWM and SPI
allocation. No signal on those pins shall be assumed valid while VDDUSB is
unpowered.

## Timing Requirements

### IO-PWM-TR-001 — Non-blocking process

PWM processing shall remain bounded by the configured channel count and shall
not call `HAL_Delay()` or wait for timer events.

### IO-PWM-TR-002 — Tick wraparound

Ramp scheduling shall use unsigned tick subtraction so it remains correct
across `HAL_GetTick()` wraparound.

### IO-PWM-TR-003 — Safe-off latency

Software safe-off shall write all compare registers within the same call that
handles the safety event. Target HIL shall measure the physical-output latency;
no certification claim is made before that measurement.

## Failure Behavior

- Invalid channel or duty: reject and retain all previous channel state.
- Timer/channel initialization failure: force all channels off and remain not
  ready.
- Fault or state transition: synchronously force all channels off.
- Lease release or expiration: synchronously force all channels off.
- Unexpected generated pin mapping: do not flash; treat the CubeMX review as
  failed.
- Unknown hardware profile: compile-time failure or safe not-ready behavior;
  never silently fall back to PA8.

## Interfaces

The implementation is expected to expose:

- initialization and periodic processing;
- channel-count and channel-availability queries;
- indexed duty setters and requested/applied getters;
- an immediate all-channel safe-off operation;
- a compatibility wrapper mapping the legacy API to logical channel 0;
- a diagnostic snapshot suitable for UART reporting and host tests.

The exact C API is defined in the design document before implementation.

## Acceptance Criteria

1. Official STM32 documentation supports every selected alternate function.
2. The complete pin plan has no duplicate active assignment.
3. User-generated CubeMX configuration reports no conflict for the current
   development profile.
4. The generated diff disables TIM1/PA8 and enables TIM8_CH1–CH4 on PC6–PC9.
5. The project completes a clean warning-free ARM GCC build.
6. Host tests cover indexed duty, ramping, invalid input, partial startup
   failure, tick wraparound, and immediate all-channel safe-off.
7. Safe on-target diagnostics prove zero-duty startup and preserve CAN Phase 1
   and Phase 2 regression behavior.
8. Controlled HIL measures each enabled current-board PWM channel without a
   connected actuator or power stage.
9. Future-PCB-only and BREAK-input tests remain explicitly NOT RUN or HIL
   REQUIRED until the hardware exists.
10. No `.ioc` or generated GPIO/timer file is edited manually by Codex.

## Assumptions and Open Questions

- The current board's PA8-to-ground condition is permanent for this prototype.
- The future PCB uses a known-good STM32F446RET6 in LQFP64.
- Eight dedicated PWM pins are allocated, but the number of populated external
  buffer channels remains a schematic and cost decision.
- Native USB FS is intentionally not reserved because PA11 is allocated to
  TIM1_CH4; diagnostic USB is expected to use a UART-to-USB bridge.
- PWM bank synchronization between TIM1 and TIM8 is not required initially.
- Whether the two protected low-side outputs also support lower-frequency PWM
  through TIM4 is deferred until their external drivers are selected.
- Final BREAK polarity and source are open pending output-driver design.

## Authoritative References

- [DS10693: STM32F446xC/E datasheet](https://www.st.com/resource/en/datasheet/stm32f446re.pdf)
- [RM0390: STM32F446xx reference manual](https://www.st.com/resource/en/reference_manual/dm00135183.pdf)
- [UM1724: STM32 Nucleo-64 boards user manual](https://www.st.com/resource/en/user_manual/um1724-stm32-nucleo64-boards-mb1136-stmicroelectronics.pdf)
