# BOM and Prototype Assembly Notes

## Authoritative Purchase List

The current ordered prototype BOM is:

- `docs/bom/PLC_V1_Digikey_Bills Of Materials.csv`

The CSV contains reference designators, per-board quantity, recommended order
quantity, part category, value, exact PCB footprint, manufacturer and MPN,
DigiKey part number, purchase status, supplier URL, and assembly notes. It is
the only retained procurement export; older upload/order/XLSX duplicates were
removed during the bare-metal freeze.

Supplier stock, pricing, lifecycle, and web links were checked in July 2026
and are not permanent facts. Do not reuse the list for another order without a
new availability and lifecycle review.

## Frozen Prototype Baseline

| Function | Selected part | PCB package / note |
|---|---|---|
| MCU | `STM32F446VET6` | LQFP100, 0.50 mm pitch |
| 24 V to 5 V buck | `LMR36510ADDAR` | PowerSOIC-8 exposed pad |
| 3.3 V regulator | `TLV76733DRVR` | WSON-6 exposed pad |
| Digital inputs | 2 x `ISO1212DBQR` | SSOP-16 |
| Low-side driver | `DRV8803PWPR` | HTSSOP-16 exposed pad |
| Analog amplifier | `TLV9002IPWR` | TSSOP-8 |
| PWM buffer | `74LCX244MTCX` | TSSOP-20 |
| Isolated CAN | `ISO1042DWR` | Wide SOIC-16 |
| Isolated RS-485 | `ISO1410DW` | Wide SOIC-16 |
| Isolated power | 2 x `R05C1TF05S-R` | One independent supply per bus |
| F-RAM | `FM25V02A-GTR` | SOIC-8, 150 mil |
| NOR Flash | `W25Q128JVSIM` | SOIC-8, 208 mil |

F-RAM and NOR packages are different widths and are not footprint
interchangeable. Exposed-pad devices require the intended solder and thermal
connection; inspect pad coverage and solder voiding during assembly.

## Deliberately Unpopulated Parts

- `R68` and `R69`: CAN termination enable links;
- `R74`: RS-485 termination enable link;
- `U23`, `U25`–`U37`, `U42`–`U47`, `U52`, and `U53`: bare PCB probe pads,
  not purchasable components;
- `SW1`: exact reset switch was not available as a verified DigiKey drop-in;
  source the exact footprint-compatible part externally or leave DNP and use
  NRST through the programming/debug connection.

The 0-ohm link part is still included as a purchased test/configuration item.
Populate a bus termination only when the controller is at a physical cable
end; never populate every node by default.

## Accepted Prototype Deviations

### Main input PTC (`U2`)

The purchased `60R300XF` has approximately 10.20 mm lead pitch while the PCB
holes are approximately 5.10 mm apart. This is not a direct mechanical match.
For this prototype only, form each lead inward by approximately 2.55 mm, keep
the bend away from the body, avoid repeated bending, and mount the body 3–5 mm
above the PCB. Inspect for cracked coating, stressed leads, damaged plating,
and shorts before power is applied.

### Analog clamp diodes (`D5`–`D8`)

`SD103AW` is a same-footprint engineering substitute for the unavailable
original part. Its capacitance and leakage differ. Validate both analog
channels for offset, settling, leakage, linearity, and fault recovery before
using measurement results for control decisions.

### Reference designators

Some PCB references retain prototype-era categories, including `U2` for the
main PTC, `U4` for the axial feedback resistor, and `Uxx` for test pads. These
names do not change electrical connectivity but can confuse assembly. The CSV
uses the actual PCB references so the purchased parts can still be located.
Do not renumber the fabricated PCB in documentation without producing a
controlled cross-reference.

## Assembly Gates

Before applying power:

1. verify every polarized capacitor, diode, LED, IC pin 1, connector pin 1,
   and exposed-pad orientation against the Gerber and datasheet;
2. verify the LQFP100, SOIC widths, terminal-block pitch, inductor land, PTC
   lead form, and switch footprints physically;
3. check continuity from every supply rail to its return and investigate any
   unexpectedly low resistance;
4. confirm controller GND, AGND, digital-input return, CAN isolated ground,
   RS-485 isolated ground, and chassis/shield nets have only their intended
   connections;
5. confirm memory chip selects are high, RS-485 direction is receive, output
   driver nENBL is high, low-side commands are low, and PWM buffers have defined
   input states before firmware can run;
6. leave all field connectors and loads disconnected;
7. use a current-limited 24 V source and bring up the power tree in stages;
8. verify 5 V, 3.3 V, analog, isolated rails, NRST, SWD, and current draw before
   flashing an application;
9. flash a direct custom-board image first and inspect read-only UART and zero
   outputs before any manual RUN or nonzero command;
10. use approved dummy loads and a documented HIL plan for output testing.

## Documentation Boundary

The 2026-07-23 schematic V3 review is retained as historical design-review
evidence. The fabricated PCB and purchased components are now fixed, so its
earlier pre-routing release language is not a current instruction to silently
change the board. Any mismatch found during assembly is handled as a recorded
prototype deviation or a future PCB revision.

This BOM does not include a certification claim, enclosure/wiring approval,
assembly process specification, or proof that a supplied part remains genuine
and within specification. Inspect received parts and retain supplier lot and
order records for traceability.
