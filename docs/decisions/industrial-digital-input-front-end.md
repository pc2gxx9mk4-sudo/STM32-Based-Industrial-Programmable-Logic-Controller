# Decision: Preliminary Industrial Digital Input Front End

## Decision

Use two TI ISO1212 dual-channel isolated digital input receivers as the
preliminary four-channel custom-PCB baseline. Keep ISO1211 single-channel parts
as the reviewed alternative if channel-to-channel isolation or an independently
packaged interlock becomes a system requirement.

## Status

Accepted for software architecture and preliminary schematic planning. IEC
61131-2 type, field topology, protection values, diagnostics, availability,
cost, and certification remain open PCB review gates.

## Context

The controller requires four 24 V-class inputs, but currently has only a
NUCLEO user button. Direct resistor division into the MCU would not provide the
isolation, controlled current, reverse-polarity behavior, or standardized input
thresholds expected from an industrial PLC-style input.

ISO1212 provides two channels in one package and supports IEC 61131-2 Type 1,
2, and 3 input characteristics through external component selection. Two parts
cover the four allocated PC0–PC3 signals without consuming another MCU
peripheral or enable GPIO.

## Consequences

- 24 V never reaches PC0–PC3 directly.
- The schematic needs two isolation packages and four independently calculated
  input networks.
- Receiver outputs require external defined bias on the MCU side.
- PC0 interlock uses healthy-high/trip-low application semantics.
- PC1–PC3 use active-high general-input semantics.
- Receiver enables shall have a defined hardware state rather than depending
  on an additional MCU pin.
- Exact `RSENSE`, `RTHR`, `CIN`, TVS, field common, and terminal choices are
  deferred until the input type and surge environment are frozen.
- This decision does not make the product a safety PLC or certify the
  interlock function.

## References

- [TI ISO1211/ISO1212 product information](https://www.ti.com/product/ISO1211)
- [ISO121x datasheet Rev G](https://www.ti.com/lit/ds/symlink/iso1211.pdf)
- [STM32F446xC/E datasheet DS10693 Rev 11](https://www.st.com/resource/en/datasheet/stm32f446mc.pdf)
