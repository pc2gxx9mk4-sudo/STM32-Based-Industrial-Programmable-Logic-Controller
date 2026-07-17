# Protected Low-Side Output Driver Decision

## Decision Status

Status: PRELIMINARY HARDWARE BASELINE; SCHEMATIC AND HIL APPROVAL REQUIRED

Date: 2026-07-17

## Decision

Use one TI DRV8803PWP as the preliminary driver for the two 24 V low-side
product outputs. Populate OUT1/OUT2 as field outputs, control them with PB6/PB7,
use PB5 for global active-low enable, and capture common active-low fault on
PB4. Hold IN3/IN4 inactive and do not expose OUT3/OUT4 as product outputs.

This decision reserves software and pin architecture. It does not approve a
PCB for manufacture or establish a final current, thermal, transient, or
compliance rating.

## Why DRV8803

- The manufacturer lists the device active.
- Its 8.2 V to 60 V operating range includes a nominal 24 V field supply.
- Parallel 3.3 V-compatible inputs avoid consuming the planned storage SPI bus.
- Integrated low-side MOSFETs provide overcurrent and thermal protection.
- A common open-drain `nFAULT` reports overcurrent and overtemperature.
- Integrated clamp diodes and VCLAMP support inductive-load design.
- The PWP thermal-pad package is practical for a four-layer board.

## Important Limitations

- The part contains four channels but the product uses only two.
- Typical on-resistance is approximately 0.5 ohm and increases with
  temperature, so dissipation must be calculated at worst case.
- The overcurrent trip is much higher than the preliminary 500 mA product
  target. It protects the IC but is not branch, connector, or load protection.
- `nFAULT` is common and does not identify the failed channel.
- Overcurrent and thermal protection automatically retry or resume. Firmware
  must capture the fault, globally disable the driver, and latch a controller
  fault.
- The driver is not galvanically isolated.

## Reset and Fault Network

- PB6/IN1 and PB7/IN2: external pull-downs ensure channel off.
- PB5/`nENBL`: external pull-up ensures global disable when the MCU is not
  driving. The device internal pull-down alone is not fail-safe for this use.
- PB4/`nFAULT`: 3.3 V pull-up and falling-edge EXTI; ISR only latches a flag.
- RESET: held inactive low; global shutdown uses `nENBL`.
- IN3/IN4: tied inactive low with reviewed bias.

## Electrical Work Still Required

Before schematic approval:

1. Define load types, maximum steady/inrush current, duty cycle, and ambient.
2. Calculate worst-case channel and package dissipation with simultaneous loads.
3. Select connector, copper width, vias, branch protection, and wire rating.
4. Calculate VCLAMP, TVS, bulk capacitance, and maximum inductive energy.
5. Design 24 V reverse-polarity, surge, ESD/EFT, and supply-fault protection.
6. Review field/controller ground partitioning or replace the architecture with
   an isolated output solution.
7. Verify external pull values against leakage, reset state, and rise/fall time.
8. Review failure modes for open ground, missing 3.3 V, missing 24 V, short to
   24 V, short to ground, and cross-channel wiring.

## Alternatives Considered

### Infineon TLE8102SG

Provides two channels, current sense, and richer diagnostics, but the
manufacturer marks it end-of-life. It is not selected for a new PCB.

### onsemi NCV8402D/NCV8406 dual protected MOSFETs

Provide compact dual low-side protection and lower on-resistance, but expose
less direct system-level fault information. They remain alternatives if the
final design uses separate current/fault monitoring.

### Discrete MOSFET plus gate/protection circuit

Can optimize current and resistance, but requires a larger independently
verified protection and diagnostic design. It remains an option if DRV8803
thermal loss or current threshold is unacceptable.

### High-side industrial switch

Several newer industrial devices provide stronger per-channel diagnostics,
but changing from the frozen low-side product interface affects field wiring
and system requirements. Such a change requires an explicit architecture
decision rather than an implementation substitution.

## Revisit Triggers

Reopen this decision if any of the following occurs:

- required continuous current exceeds 500 mA per channel;
- galvanic output isolation becomes mandatory;
- per-channel open-load or current diagnostics become mandatory;
- worst-case dissipation or clamp energy fails margin;
- supply availability or lifecycle changes;
- field wiring is changed from sinking to sourcing outputs.
