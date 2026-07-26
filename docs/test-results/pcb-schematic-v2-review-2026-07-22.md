# PCB Schematic V2 Review Record

## Review Identification

- Date: 2026-07-22
- Review type: schematic, exported netlist, and active BOM release audit
- Inputs:
  - `/Users/ericlin/Downloads/SchematicsV2PDF.pdf`
  - `/Users/ericlin/Downloads/SchematicsV2.enet`
  - `/Users/ericlin/Downloads/BOM_V2.csv`
- Result: **FAIL — CORRECTION REQUIRED BEFORE PCB RELEASE**
- PCB layout reviewed: no
- Altium ERC report supplied: no

This review covers the supplied exports only. It does not approve PCB pad
geometry, copper, creepage, clearances, thermal performance, shielding, EMC,
connector accessibility, or assembly data.

## Review Method

1. Rendered and visually inspected every page of the 13-page PDF.
2. Parsed the EasyEDA electrical net export and inspected critical component
   pin-to-net mappings.
3. Imported and inspected all 70 grouped rows from the tab-delimited BOM export.
4. Compared the implementation with the frozen correction list in
   `docs/bom.md`.

The PDF renderer reported repeated missing embedded-font mappings. The
schematic geometry and electrical text remained readable, but the PDF shall be
re-exported with fonts embedded for the next release candidate.

## Passed Corrections

### Isolated bus power and ground domains

- `U8` input: controller `5V/GND`; output: `CAN_ISO_5V/CAN_ISO_GND`.
- `U48` input: controller `5V/GND`; output:
  `RS-485_ISO_5V/RS485_GND`.
- `U7` and `U18` use the corresponding isolated supplies and returns.
- `R46` and `R47` are absent.
- A component-level cross-domain search found only the intended isolation
  converters and isolated transceivers spanning controller and isolated nets.

Result: PASS for `BOM-CR-001` and `BOM-CR-002`.

### CAN selectable split termination

- `R68` and `R69` are independent 0-ohm selection links.
- `R70` and `R71` are 60.4 ohm termination legs.
- `C84` connects the split midpoint to `CAN_ISO_GND`.
- The network is on the connector side of the common-mode choke.

Result: PASS for `BOM-CR-003`. Replace the generic 50 V `C84` BOM entry with
`C0805C472K1RECAUTO`, 4.7 nF, 100 V, X7R, 0805. The previously selected
`GRM188R72A472KA01D` remains an approved 0603 alternate.

### Low-side field output connector

- `F2`: `24V` to `CN8` pin 1 protected supply.
- `F3`: `24V` to `CN8` pin 3 protected supply.
- `CN8` pin 2 is `OUT1`; pin 4 is `OUT2`.
- Both PTCs are `2920L050DR`, 60 V, 500 mA hold parts.

Result: PASS for `BOM-CR-005`.

### PWM input safe state

- `R60..R67` provide one 100 kohm pulldown per PWM buffer input.
- `U51` pins 1 and 19, both active-low output enables, are tied to controller
  GND.

Result: PASS for `BOM-CR-006`.

### Analog ground and protected digital-input resistors

- MCU VSSA, analog connector returns, divider returns, shunt return, op-amp
  return, filter returns, clamp returns, and analog TVS returns use `AGND`.
- `R2` is the defined 0-ohm `GND` to `AGND` star link.
- `R56..R59` are `MMA02040C1001FB300` pulse-qualified MELF parts.

Result: PASS for `BOM-CR-007`; resistor portion of `BOM-CR-009` passes.

## Release-Blocking Findings

### V2-F-001: RS-485 termination remains on the transceiver side

Net evidence:

- `R31`: `RS485_B_IC` to `RS485_B`
- `R32`: `RS485_A_IC` to `RS485_A`
- `R44/R72`: termination path between `RS485_A_IC` and `RS485_B_IC`

Required correction:

```text
RS485_A -- R44 120 ohm -- R72 0 ohm/DNP -- RS485_B
```

The complete termination network must be on the connector side of `R31/R32`.
The default assembled state shall be open.

### V2-F-002: Cable shield/chassis net is absent

Net evidence:

- `CN2` and `CN3` pins 3 and 4 are both `CAN_ISO_GND`.
- `CN7` pins 3 and 4 are both `RS485_GND`.

Required correction:

- Pin 3: isolated signal reference.
- Pin 4: new `CHASSIS` net.
- Keep `CHASSIS` separate from controller GND, `CAN_ISO_GND`, and
  `RS485_GND` by default. Do not add an unreviewed direct DC bond.

### V2-F-003: DRV8803 VM bulk capacitor is missing

No 100 uF capacitor or `EEE-FK1H101GP` exists in the V2 net export or active
BOM. Only `C71`, 100 nF, is fitted at the DRV8803 supply.

Required correction: add one `EEE-FK1H101GP`, 100 uF/50 V, from `24V` at the
`U19` VM supply to GND. Place it physically close to `U19` and the output
current return path.

### V2-F-004: Analog divider accuracy remains below the frozen baseline

- `R18`: generic 100 kohm, 1% part.
- `R19`: `RC1206FR-0733K2L`, 33.2 kohm, 1%.

Required correction:

- `R18 = RT1206BRD07100KL`, 100 kohm, 0.1%.
- `R19 = RT1206BRD0733K2L`, 33.2 kohm, 0.1%.
- Keep `R14 = RT1206BRD07120RL`, 120 ohm, 0.1%.

### V2-F-005: Field connector organization and naming remain incomplete

- Digital inputs remain split between four-position `CN5` and ground-only
  `CN6`.
- The field return is still named `FGND`.
- PWM groups remain split between signal-only `CN9/CN10` and ground-only
  `CN12/CN13`.

Required correction:

- Replace `CN5/CN6` with one five-position connector:
  `DI1, DI2, DI3, DI4, DI_COM`.
- Replace `CN9/CN12` with one five-position connector:
  `PWM1, PWM2, PWM3, PWM4, GND`.
- Replace `CN10/CN13` with one five-position connector:
  `PWM5, PWM6, PWM7, PWM8, GND`.
- Remove `CN6`, `CN12`, and `CN13` after consolidation.

### V2-F-006: LED semantics remain reversed

- PA5 drives the green `LTST-C191KGKT` but is labelled FAULT.
- PC5 drives the red `LTST-C191KRKT` but is labelled STATUS.

Required correction: PA5/green is STATUS; PC5/red is FAULT. Rename the
footprints to a neutral `LED0603` name.

### V2-F-007: BOM and reference data are not release-ready

- Main fuse still uses reference `U2`.
- Buck feedback resistor still uses reference `U4` and a large through-hole
  footprint.
- Test points still use `U` references.
- `C36/C75` use a supplier placeholder instead of an exact manufacturer MPN.

Required correction:

- Rename the main fuse to `F1` and set its description to `MAIN_INPUT_FUSE`.
- Rename the 24.9 kohm buck feedback resistor to an `R` reference and fit
  `RC0805FR-0724K9L` in 0805.
- Rename all test points to `TPxx`.
- Assign `GRM31CR71A226KE15L` to both `C36` and `C75`.
- Reannotate and regenerate the BOM after all connector changes.

## Next Export Acceptance Gate

The next candidate shall include:

1. Revised schematic PDF with embedded fonts.
2. Revised electrical netlist.
3. Revised active BOM with exact manufacturer part numbers.
4. Altium ERC report with every warning resolved or explicitly justified.
5. Altium PCB document after the schematic/netlist audit passes.

The schematic may proceed to PCB-layout review only when every release-blocking
finding above is closed. Ordering the full component kit or releasing PCB
fabrication files remains blocked.
