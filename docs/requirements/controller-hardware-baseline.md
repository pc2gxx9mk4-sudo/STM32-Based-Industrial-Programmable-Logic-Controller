# Controller Hardware Baseline Requirements

## Document Status

Status: USER-FROZEN AND PROCURED; PCB HIL APPROVAL OPEN

Date: 2026-07-18

Procurement update: on 2026-07-26 the user confirmed that the PCB and
components had been ordered and instructed that footprints, nets, and material
choices are frozen. This freezes the as-ordered prototype; it does not convert
unexecuted electrical, thermal, EMC, or safety tests into PASS results.

## Problem Statement

The firmware architecture now covers the planned controller functions, but a
single, purchasable custom-controller hardware baseline is required before a
four-layer schematic and PCB can be captured. The baseline must preserve the
implemented software interfaces, avoid STM32 pin conflicts, default all
actuator paths safe, and remain within the CAD 150–200 controller-electronics
budget target.

This document freezes the schematic input to the next PCB phase. It does not
claim EMC compliance, functional-safety certification, environmental
qualification, or approval to order a PCB.

## In Scope

- Future custom-board MCU/package and complete pin allocation.
- 24 V input protection, regulated 5 V intermediate rail and 3.3 V logic rail.
- Four isolated 24 V digital inputs.
- Two protected non-isolated 24 V low-side outputs.
- One 0–10 V and one 4–20 mA non-isolated analog input.
- Eight buffered 3.3 V logic PWM outputs.
- Isolated CAN and isolated half-duplex RS-485 physical layers.
- UART-to-USB diagnostic bridge, SWD/SWO, reset, boot, indicators.
- Shared SPI2 F-RAM and NOR storage.
- Current DigiKey procurement snapshot and explicit alternates policy.
- Schematic-level grounding, isolation, startup and DNP rules.

## Out of Scope

- PCB placement, routing, stack-up field-solver work, Gerber release, or order.
- Enclosure, DIN-rail mechanics, cable assemblies, external loads, relays,
  contactors, sensors, or a 24 V power supply.
- Certified safety functions, SIL/PL claims, mains power, or hazardous energy.
- Final surge, EFT, ESD, RF immunity, emissions, thermal, vibration, ingress,
  or environmental qualification.
- Programming production keys, option bytes, readout protection, or serial
  numbers on a real unit.
- Hand editing CubeMX-generated GPIO or peripheral initialization.

## Functional Requirements

| ID | Requirement |
|---|---|
| HWB-FR-001 | The custom-board MCU shall be STM32F446VET6, LQFP100, 512 KiB Flash, industrial temperature suffix 6. |
| HWB-FR-002 | Every firmware-assigned signal shall have one unique bonded MCU pin and a datasheet-confirmed GPIO mode or alternate function. |
| HWB-FR-003 | The custom board shall provide 24 V nominal power input, a regulated `+5V_MAIN` intermediate rail and a separately regulated `+3V3` rail for the MCU and logic. |
| HWB-FR-004 | Four 24 V sinking digital inputs shall use two ISO1212 receivers configured for IEC 61131-2 Type 3 nominal thresholds. |
| HWB-FR-005 | Digital input 1 shall feed PC0 and retain dedicated healthy-high interlock semantics; inputs 2–4 shall feed PC1–PC3. |
| HWB-FR-006 | Two low-side outputs shall use DRV8803 OUT1/OUT2 controlled by PB6/PB7, global active-low disable PB5, and active-low fault PB4. |
| HWB-FR-007 | The 0–10 V input shall be scaled and buffered into PA0; the 4–20 mA input shall use a precision shunt and buffer into PA1. |
| HWB-FR-008 | TIM8 PC6–PC9 and TIM1 PA8–PA11 shall feed eight non-inverting 3.3 V logic buffer channels. |
| HWB-FR-009 | CAN1 PB8/PB9 shall connect through an ISO1042 isolated CAN transceiver and independent isolated 5 V supply. |
| HWB-FR-010 | USART3 PC10/PC11 and PC12 direction shall connect through an ISO1410 isolated half-duplex RS-485 transceiver and independent isolated 5 V supply. |
| HWB-FR-011 | USART2 PA2/PA3 shall connect to a self-powered CP2102N USB bridge; native STM32 USB shall remain unused. |
| HWB-FR-012 | SPI2 PB13/PB14/PB15 shall be shared by FM25V02A F-RAM and W25Q128JV NOR, with independent PA4 and PC4 chip selects. |
| HWB-FR-013 | The board shall preserve SWDIO, SWCLK, SWO, NRST, BOOT0 and physical maintenance access. |
| HWB-FR-014 | Status and fault LEDs shall remain on PA5 and PC5. |
| HWB-FR-015 | The final schematic net names and connector pin order shall match `docs/schematics.md`. |
| HWB-FR-016 | The populated `+3V3` steady-state design load shall not exceed 250 mA until LDO thermal characterization approves a larger allocation. |
| HWB-FR-017 | CAN and RS-485 shall use separate regulated 5 V isolated converters whose guaranteed output range remains within the corresponding transceiver supply range. |
| HWB-FR-018 | The 5 V rail budget shall include maximum transceiver current, isolated-converter loss, logic load and temperature derating and remain below the 1 A buck rating. |

## Safety Requirements

| ID | Requirement |
|---|---|
| HWB-SR-001 | No 24 V, 0–10 V, 4–20 mA, CANH/CANL, or RS-485 A/B conductor shall connect directly to an MCU pin. |
| HWB-SR-002 | DRV8803 nENBL shall have an external pull-up so the driver is disabled while the MCU is reset, unpowered, or high impedance. |
| HWB-SR-003 | DRV8803 IN1/IN2 and every PWM-buffer input shall have an external pull-down so an undriven MCU cannot command an active output. |
| HWB-SR-004 | The main 24 V input shall include resettable overcurrent protection, reverse-polarity protection, and a TVS whose maximum clamp remains below the 60 V output-driver and 65 V buck limits under the qualified source impedance. |
| HWB-SR-005 | Each exported +24 V load feed shall have independent 500 mA resettable branch protection. This is wiring protection, not precision current limiting. |
| HWB-SR-006 | A sustained 24 V miswire on the 4–20 mA input shall be current-limited by a 60 V, 50 mA-hold PTC before the shunt/TVS network. |
| HWB-SR-007 | CAN field ground, RS-485 field ground, digital-input field common, controller ground, analog ground and chassis shall remain separate nets except at the explicitly documented optional bonds. |
| HWB-SR-008 | CAN and RS-485 termination shall be population- or jumper-selectable and disabled by default; only physical bus ends may enable termination. |
| HWB-SR-009 | Isolation-barrier copper clearances, slots, package courtyards and chassis strategy shall be reviewed against the final working-voltage and pollution-degree requirements before layout approval. |
| HWB-SR-010 | The selected isolated DC/DC modules establish only a prototype functional-isolation baseline. No reinforced-insulation claim is permitted without system-level review and qualification. |
| HWB-SR-011 | Field outputs and analog inputs share controller 0 V in this cost baseline. Documentation and connectors shall not imply galvanic isolation for those interfaces. |
| HWB-SR-012 | All exposed logic PWM outputs shall be labelled 3.3 V logic-only and shall not directly drive motors, solenoids, relays or 24 V loads. |
| HWB-SR-013 | The board shall retain the firmware immediate-safe path: requested duty zero, applied duty zero, timer compare zero, low-side driver disabled, and state-machine exit from RUNNING on fault or communication-loss conditions. |

## Timing and Electrical Requirements

| ID | Requirement |
|---|---|
| HWB-TR-001 | The 5 V buck and 3.3 V LDO shall support the 180 MHz MCU profile and all simultaneously populated loads with at least 30% steady-state current margin after measured validation. |
| HWB-TR-002 | CAN shall support the firmware 500 kbit/s profile on qualified external hardware. |
| HWB-TR-003 | RS-485 shall support the firmware 38,400 bit/s, 8-E-1 Modbus RTU profile and direction timing. |
| HWB-TR-004 | PWM buffers shall preserve the implemented 20 kHz outputs without pulse-width distortion that violates the 1% duty-step diagnostic tolerance. |
| HWB-TR-005 | Analog RC networks shall settle within the existing approximately 10 ms acquisition period and shall be validated against ADC sample time and op-amp stability. |
| HWB-TR-006 | Digital-input hardware delay plus firmware qualification shall meet the existing interlock and debounce timing requirements. |

## Failure Behaviour

- Loss of MCU 3.3 V leaves DRV8803 disabled and its channel inputs low.
- MCU reset leaves storage chip selects high, RS-485 transmit disabled, low-side
  outputs disabled, and PWM-buffer inputs low.
- An unknown F-RAM identity leaves persistent storage not ready.
- Missing isolated power leaves the associated bus unavailable but shall not
  energize an actuator.
- CAN or RS-485 communication loss invokes the existing local firmware
  fail-safe path; it must not depend on successful transmission of a reply.
- Output overcurrent or overtemperature asserts DRV8803 nFAULT, disables the
  bank and latches the existing controller fault path.
- Analog invalidity is reported and may inhibit only functions whose configured
  safety policy requires that measurement; it is not a universal RUN gate.

## Interfaces

The authoritative logical-to-physical mapping is:

```text
firmware module -> MCU pin/AF -> protection/buffer/transceiver -> connector
```

Exact component pins, net names, passives and connector order are frozen in
`docs/schematics.md`. Exact orderable parts and inventory evidence are frozen
in `docs/bom.md`.

## Acceptance Criteria

1. The LQFP100 pin audit reports no duplicated assignments or AF conflicts.
2. Every active BOM line has an exact manufacturer part number, package and
   source link; inventory is dated and marked volatile.
3. One-unit controller electronics estimate is within CAD 150–200 excluding
   PCB, assembly, enclosure, cables, loads, tax and shipping.
4. Schematic wiring includes every IC pin, supply pin, exposed pad, no-connect,
   pull, termination, protection and connector pin.
5. Current NUCLEO firmware remains unchanged at generated GPIO level and still
   passes all clean host and ARM builds.
6. The custom-board CubeMX migration is expressed as a user-executed checklist,
   not hand-written generated code.
7. All unexecuted electrical, HIL, EMC and PCB checks remain explicitly
   `NOT RUN` or `HARDWARE REQUIRED`.

## Assumptions and Open Questions

- Nominal field supply is 24 VDC and does not exceed the qualified transient
  environment. Final IEC installation category is not yet known.
- Output loads are no more than 500 mA steady per channel; inrush and inductive
  energy remain qualification inputs.
- The cost baseline accepts shared controller/analog/output ground while CAN,
  RS-485 and digital inputs are isolated groups.
- Eight PWM channels are provided as buffered 3.3 V logic, not 5 V power.
- HSE and LSE crystals are DNP because the current firmware uses HSI/LSI.
- The final enclosure/PE/shield architecture, ambient range, cable lengths and
  required certification are open and must be frozen before PCB release.
