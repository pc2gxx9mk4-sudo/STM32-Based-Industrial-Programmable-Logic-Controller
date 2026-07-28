# External CAN Interface Requirements

## Document Status

Status: IMPLEMENTED; EXTERNAL HARDWARE VALIDATION PENDING

Date: 2026-07-17

Target: STM32F446RET6, LQFP64, classic CAN 2.0B at 500 kbit/s

## Problem Statement

The firmware currently runs CAN1 in MCU-internal loopback. That profile proves
the controller, dispatcher, protocol, and telemetry paths, but it cannot operate
an external CAN bus. The future controller requires a defined physical-layer
component set and a software service that can safely support both the existing
single-board loopback profile and a future normal-mode isolated CAN interface.

Only one NUCLEO-F446RE is currently available. No external transceiver, second
CAN node, cable, or termination hardware is available. Software evidence must
therefore be separated from physical-bus evidence.

## Sources of Authority

- [STM32F446xC/E datasheet DS10693 Rev 11](https://www.st.com/resource/en/datasheet/stm32f446mc.pdf)
- [STM32F446 reference manual RM0390](https://www.st.com/resource/en/reference_manual/dm00135183.pdf)
- [ISO1042 datasheet](https://www.ti.com/lit/gpn/iso1042)
- [RECOM R-REF03-CAN1 isolated CAN reference design](https://recom-power.com/pdf/Eval-Boards/R-REF03-CAN1.pdf)

The checked package is specifically STM32F446RE in LQFP64. Features or pins
available only on LQFP100, LQFP144, UFBGA144, or WLCSP81 are not available to
the custom-board baseline.

## In Scope

- Freeze the baseline isolated CAN transceiver and isolated-power approach.
- Verify CAN and all existing future-PCB pin assignments against DS10693.
- Support CubeMX-generated CAN1 internal-loopback and normal modes.
- Validate generated CAN policy before starting the service.
- Use an unrestricted hardware filter only in internal loopback.
- Use an exact standard-data-frame identifier list in normal mode.
- Detect error-warning, error-passive, bus-off, and recovery transitions.
- Invalidate remote ownership and force immediate safe output on bus-off.
- Apply a non-blocking stable recovery holdoff before application traffic resumes.
- Preserve CanDispatcher as the only application receive-FIFO consumer.
- Add host tests for normal-mode configuration and recovery state behavior.
- Retain the existing safe on-target internal-loopback diagnostics.

## Out of Scope

- Claiming external CAN communication without a transceiver and second node.
- Final TVS, common-mode choke, connector, shield, cable, and enclosure selection.
- EMC, ESD, EFT, surge, isolation-production, or certification claims.
- CAN FD payloads; STM32F446 bxCAN remains classic CAN 2.0B.
- Automatically entering RUNNING, clearing a real fault, or commanding nonzero PWM.
- Hand-editing CubeMX-owned GPIO or generated CAN initialization code.
- Final PCB schematic capture or layout.

## Hardware Requirements

### CAN-PHY-HR-001 — MCU interface

CAN1 shall use PB8/CAN1_RX and PB9/CAN1_TX with alternate function AF9. No CAN
transceiver signal may connect to any other allocated MCU function without a
new package-level conflict review.

### CAN-PHY-HR-002 — Isolated transceiver baseline

The custom-PCB baseline shall use TI ISO1042 in the 16-pin wide-body DW package
or a formally reviewed equivalent. VCC1 shall use the MCU 3.3 V logic supply;
VCC2 shall use an isolated 5 V supply. The transceiver shall support classic CAN
at 500 kbit/s, at least ±70 V DC bus-fault protection, and galvanic isolation.

### CAN-PHY-HR-003 — Isolated power baseline

The initial isolated-power reference shall be RECOM R1SX-3.305/H, converting the
logic-side 3.3 V rail to an isolated 5 V bus-side rail, following the
R-REF03-CAN1 reference design. Final power, temperature, regulation, creepage,
availability, and cost checks remain a PCB review gate.

### CAN-PHY-HR-004 — Reset-safe bus state

ISO1042 TXD shall have an external pull-up to VCC1 so an uninitialized or
high-impedance MCU output requests the recessive state. The transceiver's
dominant-timeout function is additional protection and shall not replace the
pull-up or correct firmware behavior.

### CAN-PHY-HR-005 — Termination and protection

The schematic shall provide selectable 120-ohm termination or reviewed split
termination, bus-side transient protection, optional common-mode choke routing,
and an isolated bus reference connection. Exact parts and values require the
later schematic and EMC review.

### CAN-PHY-HR-006 — Package power facts

The LQFP64 package has no external VDDUSB pin; that domain is internally tied to
VDD. It also has no VCAP_2 pad and does not bond PB11. PCB symbols, power rules,
and firmware pin plans shall reflect those package-specific facts.

## Functional Requirements

### CAN-PHY-FR-001 — Explicit service configuration

`CanService_Init()` shall receive a fixed configuration containing the accepted
normal-mode standard request identifiers and recovery holdoff duration. It shall
reject null or out-of-range configuration without starting CAN.

### CAN-PHY-FR-002 — Supported generated modes

The service shall accept only CubeMX-generated `CAN_MODE_LOOPBACK` and
`CAN_MODE_NORMAL`. Silent and silent-loopback modes are outside this module and
shall fail initialization.

### CAN-PHY-FR-003 — Normal-mode policy validation

Normal mode shall require automatic bus-off management and automatic
retransmission. Initialization shall fail if the generated configuration does
not enable both. Loopback shall preserve the current generated policy.

### CAN-PHY-FR-004 — Mode-specific filtering

Internal loopback shall accept all frames so raw and protocol integration
diagnostics continue to receive their own transmissions. Normal mode shall
accept only the fixed configured list of 11-bit standard data-frame request IDs
into FIFO0. The current list contains normal control, application-update
control, and application-update data requests. Extended frames, remote frames,
telemetry echoes, and unrelated IDs shall not pass the normal-mode hardware
filter.

### CAN-PHY-FR-005 — Mode reporting

The service diagnostic snapshot and UART startup/status output shall identify
the active mode as `LOOPBACK`, `NORMAL`, or `UNSUPPORTED`. Output shall never
hard-code loopback after normal-mode support exists.

### CAN-PHY-FR-006 — Recovery state

The service shall expose `NOT_INITIALIZED`, `OPERATIONAL`, `BUS_OFF`, and
`RECOVERY_HOLDOFF` states. Bus-off shall make the service non-operational before
application transmit or receive processing continues.

### CAN-PHY-FR-007 — Stable recovery

After bxCAN automatic bus-off recovery clears the bus-off condition, the service
shall require a continuous error-warning/error-passive/bus-off-free holdoff
before becoming operational. A new error shall restart or cancel that holdoff.

### CAN-PHY-FR-008 — Bounded diagnostics

Bus-off entries, completed recoveries, recovery interruptions, and suppressed
transmit/receive attempts shall use saturating counters. Tick comparisons shall
remain correct across `HAL_GetTick()` wraparound.

### CAN-PHY-FR-009 — Dispatcher ownership

CanDispatcher shall remain the only application caller of
`CanService_TryReceive()`. Recovery handling shall not create a second FIFO
consumer.

## Safety Requirements

### CAN-PHY-SR-001 — Immediate bus-off safe path

The first observed bus-off entry shall invalidate any active CAN control lease,
set all PWM requested/applied duty and timer compare values to zero through
`PwmControl_ForceSafeOff()`, and request STANDBY when currently RUNNING.

### CAN-PHY-SR-002 — No ownership restoration

Bus recovery shall not restore a previous client ID, session token, requested
duty, applied duty, RUNNING state, or response cache entry.

### CAN-PHY-SR-003 — Non-operational traffic suppression

Application sends and receive dispatch shall remain disabled during BUS_OFF and
RECOVERY_HOLDOFF. Failed or suppressed traffic shall not block the main loop.

### CAN-PHY-SR-004 — Diagnostic safety

Default target diagnostics shall remain non-driving. External bus fault tests
shall be marked HIL REQUIRED and shall not be simulated by shorting MCU pins or
driving CANH/CANL directly. Self-loopback diagnostic suites shall refuse to
start when the generated CAN mode is not internal loopback.

## Timing and Resource Requirements

- CAN bit rate: 500 kbit/s.
- Current bit timing: 42 MHz APB1, prescaler 6, 14 time quanta per bit,
  BS1=11 TQ, BS2=2 TQ, SJW=1 TQ, sample point approximately 85.7%.
- Recovery holdoff: 1000 ms continuously error-free after hardware bus-off exit.
- No `HAL_Delay()`, busy waiting, heap allocation, or blocking bus recovery.
- At most one received frame remains dispatched per main-loop iteration.
- Filter and configuration storage shall be fixed-size.

## Failure Behavior

- Invalid configuration: initialization fails, service remains not ready.
- Filter or HAL start failure: initialization fails, no application traffic.
- Error warning/passive: record state; do not modify outputs solely for warning.
- Bus-off: immediate lease invalidation and safe-off; traffic disabled.
- Repeated error during holdoff: holdoff restarts and traffic remains disabled.
- Isolated power/transceiver absent: normal-mode physical tests remain NOT RUN;
  no successful external communication is claimed.

## Acceptance Criteria

1. The LQFP64 pin audit contains no duplicate assignments and identifies all
   unbonded/package-specific resources.
2. Hardware selection and its remaining schematic gates are documented.
3. Requirements, design, implementation, and tests agree on mode and recovery.
4. Host tests cover both loopback and normal configurations, exact filters,
   bus-off entry, holdoff, repeated errors, recovery, and tick wraparound.
5. Existing PWM, CAN protocol, CAN telemetry, and dispatcher tests pass.
6. Clean ARM build completes without warnings.
7. The single available board passes the existing internal-loopback diagnostics.
8. External CAN cases remain `HIL REQUIRED` until the required hardware exists.

## Assumptions and Open Questions

- The final product benefits from galvanic CAN isolation; this is the current
  engineering baseline, not a safety certification claim.
- The final 24 V input power architecture and isolated-power thermal budget are
  not yet frozen.
- Exact protection, connector, shield, and termination parts remain open until
  schematic capture.
- Maximum cable length, node count, grounding method, and installation category
  remain system-level inputs for the PCB review.
