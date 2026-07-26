# PCB Schematic V3 Review Record

## Review Identification

- Date: 2026-07-23
- Inputs:
  - `/Users/ericlin/Downloads/SchematicsV3PDF.pdf`
  - `/Users/ericlin/Downloads/NetlistsV3.tel`
  - `/Users/ericlin/Downloads/BOM_V3.csv`
- PDF pages reviewed: 13 of 13
- BOM populated groups reviewed: 72
- Result: **CONDITIONAL PASS FOR PCB COMPONENT PLACEMENT**
- Routing release: not granted
- Fabrication release: not granted
- Altium/EasyEDA ERC report supplied: no
- PCB layout document supplied: no

## Scope and Method

The PDF was rendered page by page and visually inspected. The tab-delimited BOM
was imported with the spreadsheet runtime and checked through its complete used
range. The electrical netlist was parsed to verify critical pin-to-net mappings,
ground-domain boundaries, termination networks, output safe-state components,
and software-to-connector PWM channel order.

This review does not approve footprints, courtyards, creepage, clearance,
thermal design, copper current capacity, EMC behavior, or mechanical access.
The PDF remains electrically readable but still produces missing embedded-font
mapping warnings. Re-export it with embedded fonts for the manufacturing
document set; this is not a PCB placement blocker.

## Critical Topology Results

| Area | Result | Evidence |
|---|---|---|
| Controller/analog ground | PASS | `R2` is the defined GND-to-AGND star link; analog connector, clamps, filters, divider, shunt, op-amp and MCU VSSA use AGND. |
| CAN isolation | PASS | `U8` supplies only `CAN_ISO_5V/CAN_ISO_GND`; `U7` is the intended isolation boundary. |
| RS-485 isolation | PASS | `U48` supplies only `RS-485_ISO_5V/RS485_GND`; `U18` is the intended isolation boundary. |
| Digital-input isolation | PASS | `U16/U17` are the only active devices spanning controller GND and the isolated field-return domain. |
| Chassis separation | PASS | `CHASSIS_GND` connects only to pin 4 of `CN2/CN3/CN7`; no default DC bond to a signal ground was found. |
| CAN termination topology | PASS | `R68/R70`, `R69/R71`, and `C84` form selectable external-side split termination. |
| RS-485 termination topology | PASS | `R73/R74` connect between external `RS485_A` and `RS485_B`, after `R31/R32`. |
| Analog scaling | CONDITIONAL | `R75` is the correct 100 kohm, 0.1% top resistor; `R19` remains a 1% part in the BOM. |
| Low-side outputs | PASS | `CN8` supplies independently protected 24 V through `F2/F3`; `U19` drives `OUT1/OUT2`; `C85` supplies 100 uF VM bulk. |
| PWM safe state | PASS | `R60..R67` provide eight individual pulldowns; `U51` OE pins 1 and 19 are tied to GND. |
| PWM channel order | PASS | TIM8_CH1-CH4 map to PWM1-PWM4; TIM1_CH1-CH4 map to PWM5-PWM8. |
| SPI memories | PASS | F-RAM and NOR share SPI2 with separate CS lines; WP/HOLD pins have defined high states. |

No unintended passive bridge was found between GND, AGND, CAN_ISO_GND,
RS485_GND, the digital-input field return, or CHASSIS_GND. Components that span
two domains are the intended isolation devices, connectors with separate pins,
the MCU ground pins, and the defined AGND star link.

## Required Pre-Routing Corrections

### V3-F-001: Optional terminations are populated by default

The active BOM groups `R68`, `R69`, and `R74` with populated 0-ohm resistors.
That enables both CAN and RS-485 termination on every assembled controller.

Required action:

- Keep the footprints and nets unchanged.
- Mark `R68`, `R69`, and `R74` DNP/open in the default assembly variant.
- Populate `R68` and `R69` together only when CAN termination is required.
- Populate `R74` only when RS-485 termination is required.
- Add silkscreen labels `CAN TERM` and `RS485 TERM` near the links.

### V3-F-002: R19 does not meet the analog accuracy baseline

V3 uses `RC1206FR-0733K2L`, 33.2 kohm, 1%. Use one of:

- `TNPW120633K2BEEA`, 33.2 kohm, 0.1%, maximum 25 ppm/degree C, 1206.
- `RT1206BRD0733K2L`, 33.2 kohm, 0.1%, 1206.

No footprint or routing change is required.

### V3-F-003: C84 voltage rating remains 50 V

V3 uses `0805B472K500NT`, 4.7 nF, 50 V. Replace the BOM assignment with
`C0805C472K1RECAUTO`, 4.7 nF, 100 V, X7R, 0805.

No footprint or routing change is required.

### V3-F-004: Field-return naming and connector choice need to be frozen

Rename `FGND` to `DI_COM`; do not connect it to controller GND, PWM GND,
RS485_GND, CAN_ISO_GND, or CHASSIS_GND.

The preferred mechanical arrangement remains one five-position connector for
DI1-DI4 plus DI_COM and one five-position connector per four-channel PWM bank.
If the current separate connectors are intentionally retained, place `CN6`
immediately adjacent to `CN5`, `CN12` immediately adjacent to `CN9`, and `CN13`
immediately adjacent to `CN10`. Silkscreen shall identify each ground connector
and its associated signal connector.

### V3-F-005: Manufacturing references remain nonstandard

- Rename main input fuse `U2` to `F1` and describe it as `MAIN_INPUT_FUSE`.
- Rename buck feedback resistor `U4` to an `R` reference. The recommended BOM
  part is `RC0805FR-0724K9L` in 0805; the current large through-hole part is
  electrically functional but consumes unnecessary PCB area.
- Rename all test points from `Uxx` to `TPxx`.
- Use a neutral LED footprint name for both LED colors.

These changes do not alter electrical behavior, but they shall be completed
before BOM, pick-and-place, assembly drawing, or test documentation release.

## Layout-Specific Constraints

1. Preserve physical isolation barriers between controller, CAN, RS-485, and
   digital-input field domains. Do not place copper pours, vias, test points, or
   silkscreen features across the required barrier.
2. Place CAN and RS-485 protection at the connector edge with the shortest
   possible surge-current return to the matching isolated ground.
3. For RS-485, route connector to `R31/R32`, then to the `D11/U18` protected
   side. Keep A/B symmetric and tightly coupled.
4. Place `C85` next to the DRV8803 VM and GND pins. Route output current returns
   directly to the power return, away from AGND.
5. Place every MCU decoupling capacitor directly at its associated VDD pin and
   keep VCAP traces short, private, and free of other loads.
6. Keep the AGND region free of output, PWM, buck-switching, and digital return
   current. Place the `R2` star at the defined analog-to-digital boundary.
7. Place CAN/RS-485 termination components at the connector end of the bus
   routing and clearly label their DNP links.

## Release Gate

Component placement may begin after the five pre-routing corrections are
entered or recorded as controlled ECO items. Routing may begin only after the
connector arrangement is frozen and a clean/ERC-reviewed schematic export is
available. Fabrication remains blocked until the completed PCB layout passes a
separate layout audit.
