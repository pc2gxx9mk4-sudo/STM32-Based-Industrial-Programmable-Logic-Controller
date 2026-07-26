# Controller PCB Bill of Materials

## Document Status

Status: **HISTORICAL PRE-ORDER REVIEW; USER-FROZEN PCB AND BOM NOW ORDERED**

Review date: 2026-07-23

Procurement update: the user confirmed on 2026-07-26 that the PCB and material
order had been placed. The findings below remain useful for assembly and
bring-up risk control, but they no longer authorize footprint or net changes.
No physical HIL or manufacturing-quality claim is implied by procurement.
Reviewed inputs:

- `BOM_Schematic1_2026-07-22.csv`
- `PDF_Schematic1_2026-07-22.zip`
- `Netlist_Schematic1_2026-07-22.tel`
- `BOM_V2.csv`
- `SchematicsV2PDF.pdf`
- `SchematicsV2.enet`
- `BOM_V3.csv`
- `SchematicsV3PDF.pdf`
- `NetlistsV3.tel`

This document is the corrected procurement baseline for the submitted
schematic revisions. It is not a released manufacturing BOM. V3 closes the
major electrical-topology findings and receives the conditional layout decision
below, while fabrication and full-kit procurement remain blocked pending the
listed corrections and PCB layout review.

Stock and pricing are a DigiKey Canada snapshot observed on 2026-07-22. They
are volatile and shall be rechecked immediately before ordering. PCB
fabrication, assembly, stencil, enclosure, DIN hardware, external 24 V supply,
cabling, taxes and shipping are excluded from the cost estimate.

No PCB layout file was supplied. Pad geometry, courtyard, creepage, copper
clearance, thermal layout and physical connector placement have therefore not
been approved.

## V3 Schematic Audit Result

The V3 electrical topology receives a **conditional pass for PCB component
placement**. All 13 schematic pages, all 72 populated BOM groups, and the
critical net connectivity were reviewed. The detailed evidence is recorded in
`docs/test-results/pcb-schematic-v3-review-2026-07-23.md`.

The following edits do not change the approved topology or selected footprints,
but shall be completed before the schematic is frozen for routing:

1. Mark CAN termination links `R68/R69` and RS-485 termination link `R74` as
   DNP/open by default. They are currently included as populated 0-ohm parts in
   the active BOM.
2. Change `R19` to `TNPW120633K2BEEA` or `RT1206BRD0733K2L`, 33.2 kohm,
   0.1%, 1206. The V3 BOM still contains the 1% `RC1206FR-0733K2L`.
3. Change `C84` to `C0805C472K1RECAUTO`, 4.7 nF, 100 V, X7R, 0805. The V3
   BOM still contains `0805B472K500NT`, rated 50 V.
4. Rename the isolated digital-input return net from `FGND` to `DI_COM`.
   Keeping the separate input and PWM ground connectors is accepted only as an
   intentional mechanical choice; place each ground connector immediately next
   to its corresponding signal connector and use unambiguous silkscreen.
5. Reannotate the main fuse as `F1`, the buck feedback resistor as an `R`
   reference, and all test points as `TPxx` before generating manufacturing
   outputs. This is a manufacturing-data correction, not an electrical change.

V3 closes the important topology findings from V2:

- CAN and RS-485 use independent isolated supplies and returns.
- CAN split termination and RS-485 120-ohm termination are on the external bus
  side.
- CAN and RS-485 connector pin 4 uses the separate `CHASSIS_GND` net.
- The DRV8803 has the required `C85`, 100 uF/50 V VM bulk capacitor.
- `C86/C87` use the exact isolated-converter output capacitor MPN.
- PA5/green is STATUS and PC5/red is FAULT.
- PWM1-PWM4 map to TIM8_CH1-CH4 and PWM5-PWM8 map to TIM1_CH1-CH4.

PCB routing, fabrication release, and full-kit procurement remain blocked until
the five edits above are applied, ERC is reviewed, and the PCB document passes
the layout-specific isolation, protection, return-current, thermal, footprint,
and connector-access audit.

## V2 Schematic Audit Result

The following V2 exports were reviewed on 2026-07-22:

- `SchematicsV2PDF.pdf` (all 13 pages rendered and visually inspected)
- `SchematicsV2.enet` (electrical net connectivity inspected)
- `BOM_V2.csv` (70 grouped BOM rows inspected; the file is tab-delimited
  despite its `.csv` extension)

The V2 schematic is materially improved but is **not released**. The detailed
evidence is recorded in
`docs/test-results/pcb-schematic-v2-review-2026-07-22.md`.

| Change request | V2 status | Evidence / remaining action |
|---|---|---|
| `BOM-CR-001` RS-485 isolation | PASS | `R46/R47` are absent. No passive component bridges controller GND to `RS485_GND`. |
| `BOM-CR-002` isolated power | PASS | Separate `U8` and `U48` converters supply the CAN and RS-485 isolated domains. |
| `BOM-CR-003` CAN termination | PASS | `R68/R69` are independent 0-ohm enable links; `R70/R71` form the split termination and `C84` returns its midpoint to `CAN_ISO_GND`. Prefer the specified 100 V `C84` part. |
| `BOM-CR-004` RS-485 termination | **FAIL** | `R44/R72` still terminate `RS485_A_IC` to `RS485_B_IC`, before `R31/R32`. Move the termination to external nets `RS485_A` and `RS485_B`; default link is DNP/open. |
| `BOM-CR-005` low-side outputs | PASS | `CN8` provides protected +24 V and low-side output for each channel; `F2/F3` are `2920L050DR`. |
| `BOM-CR-006` PWM safe state | PASS | `R60..R67` provide eight individual 100 kohm pulldowns and both `U51` active-low OE pins are tied to GND. |
| `BOM-CR-007` analog ground | PASS | Analog returns use `AGND`; `R2` remains the defined controller-GND star link. |
| `BOM-CR-008` analog accuracy | **FAIL** | `R18` and `R19` remain generic 1% parts. Fit `RT1206BRD07100KL` and `RT1206BRD0733K2L`. |
| `BOM-CR-009` digital inputs | PARTIAL | `R56..R59` are the required pulse-qualified MELF parts. `FGND`, separate `CN5/CN6`, and the missing five-position DI connector still require correction. |
| `BOM-CR-010` cable shield | **FAIL** | `CN2/CN3` pins 3 and 4 are both `CAN_ISO_GND`; `CN7` pins 3 and 4 are both `RS485_GND`. Create a separate `CHASSIS` net and assign pin 4 to it. |
| `BOM-CR-011` LEDs | **FAIL** | PA5 drives the green LED but is labelled FAULT; PC5 drives the red LED but is labelled STATUS. Correct the labels and use a neutral footprint name. |
| `BOM-CR-012` designators | **FAIL** | The main fuse is still `U2`, the 24.9 kohm feedback resistor is `U4`, and test points retain `U` references. Reannotate before release. |

Additional V2 release blockers:

- Add `EEE-FK1H101GP`, 100 uF/50 V, directly across DRV8803 VM and GND near
  `U19`. V2 contains only the 100 nF `C71` at this supply.
- Assign the exact `GRM31CR71A226KE15L` MPN to both isolated-converter 22 uF
  output capacitors `C36` and `C75`; their current supplier placeholder is not a
  procurement-ready manufacturer part number.
- Consolidate `CN9/CN12` and `CN10/CN13` into two five-position PWM connectors,
  each carrying four PWM signals plus one GND.
- Re-export the PDF with embedded fonts. The electrical graphics are readable,
  but the current export generates repeated missing-font mapping warnings.

## Mandatory Schematic Corrections

| ID | Area | Required correction | Release reason |
|---|---|---|---|
| BOM-CR-001 | RS-485 isolation | Delete `R46` and `R47`. Do not connect `RS485_A_IC` to controller `+3V3` or `RS485_B_IC` to controller `GND`. | These resistors defeat galvanic isolation and can force invalid bus levels. ISO1410 already provides receiver fail-safe behavior. |
| BOM-CR-002 | Isolated power | Fit **two** `R05C1TF05S-R` modules. Use one dedicated `CAN_5V_ISO/CAN_GND` domain and one dedicated `RS485_5V_ISO/RS485_GND` domain. Connect ISO1410 VCC2 to `RS485_5V_ISO` and its complete bus-side return to `RS485_GND`. Do not share the two isolated outputs. | The submitted RS-485 bus-side supply return is on `ISO_GND`, while the transceiver return is `RS485_GND`; the bus side therefore has no valid supply loop. |
| BOM-CR-003 | CAN termination | Add an open-by-default selectable split termination on the **connector side** of the CAN choke: 60.4 ohm from CANH to midpoint, 60.4 ohm from midpoint to CANL, and 4.7 nF from midpoint to `CAN_GND`. | A CAN cable requires 120 ohm termination at its two physical ends. Split termination improves common-mode behavior. |
| BOM-CR-004 | RS-485 termination | Move `R44` to the external connector side of the 10 ohm series resistors. Make it selectable and DNP/open by default. | Termination is required only at the two physical ends of the RS-485 cable. A permanently fitted internal-side resistor is not a valid universal assembly choice. |
| BOM-CR-005 | Low-side outputs | Change `CN8` to `+24V_OUT1, OUT1, +24V_OUT2, OUT2`. Feed each `+24V_OUTx` from protected 24 V through its own `0ZCF0050FF2C` PTC. Remove the two connector GND pins from this port. | A low-side output sinks current; the load also needs a protected positive field supply. Independent branch protection is required. |
| BOM-CR-006 | PWM safe state | Add eight 100 kohm pulldowns from `TIM8_PWM1..4` and `TIM1_PWM1..4` to controller GND, placed before the buffer inputs. Keep both SN74/74LCX244 active-low OE pins tied low. | Buffer inputs must not float while the MCU is in reset or not yet configured. |
| BOM-CR-007 | Analog ground | Return the divider bottom, current shunt, op-amp ground, analog clamps and filters, analog TVS devices, and analog connector return pins to `AGND`. Keep only the defined `R2` star link between `AGND` and controller `GND`. | The submitted circuit bypasses the quiet analog-ground star and can corrupt ADC accuracy with digital/output return current. |
| BOM-CR-008 | Analog accuracy | Replace divider resistors `R18/R19` with 0.1% parts `RT1206BRD07100KL` and `RT1206BRD0733K2L`. Keep `R14 = RT1206BRD07120RL`. | The exported generic 1% divider parts do not meet the frozen measurement-accuracy baseline. |
| BOM-CR-009 | Digital inputs | Replace `R22..R25` and their 0805 footprints with pulse-qualified MELF `MMA02040C1001FB300`. Rename field return `FGND` to `DI_COM`. Consolidate `CN5/CN6` into one five-position connector carrying DI1..DI4 and DI_COM. | The current generic 0805 resistors are not the specified Type-3 input pulse parts. `FGND` is easily confused with frame/protective ground. |
| BOM-CR-010 | Cable shield | Use pin 3 as signal-domain return and pin 4 as `CHASSIS` on each four-position CAN and RS-485 connector. Keep `CHASSIS` separate from controller, CAN and RS-485 grounds by default. | Cable shield/drain and signal reference are different functions. A default DC bond would compromise isolation and EMC control. |
| BOM-CR-011 | LEDs | Relabel PA5/`LTST-C191KGKT` as **STATUS GREEN** and PC5/`LTST-C191KRKT` as **FAULT RED**. Use a neutral `LED0603` footprint name. | The submitted labels are reversed even though the electrical LED parts match the firmware allocation. |
| BOM-CR-012 | Reference designators | Rename the main fuse from `U2` to `F1` and set its description to `MAIN_INPUT_FUSE`; rename the 24.9 kohm feedback resistor from `U4` to an `R` reference, the 100 uF capacitor from `U20` to a `C` reference, and all test points from `U` references to `TP` references. Reannotate before the next export. | Correct designators prevent assembly and BOM classification errors. |

The DRV8803 IN3 and IN4 pins may remain unused: the device includes internal
input pulldowns. External ties are not required for those two unpopulated
channels. Existing IN1/IN2 pulldowns and the nENBL default-disable network shall
remain.

The submitted 1 kohm plus 1 uF ADC filter has a 1 ms time constant. It can be
retained only after acquisition-settling and channel-to-channel behavior are
characterized. The preferred starting value is 10 nF to 100 nF so that the ADC
input settles comfortably within the present approximately 10 ms acquisition
period.

## Submitted Part Disposition

| Submitted part / field | Decision | Released part or action |
|---|---|---|
| `STM32F446VET6` | Accept | Keep exact MPN and LQFP-100 footprint. |
| `LMR36510ADDAR` | Accept | Keep exact MPN and PowerPAD footprint. |
| `TLV76733DRVR` | Accept | Keep exact MPN and WSON-6 footprint. |
| `ISO1212DBQR` | Accept | Keep both devices and SSOP-16 DBQ footprint. |
| `DRV8803PWPR` | Accept | Keep exact MPN and HTSSOP-16 PowerPAD footprint. |
| `TLV9002QPWRQ1` | Substitute | Use `TLV9002IPWR`; same dual RRIO function, pinout and TSSOP-8 package. |
| `SN74LVC244APWR` | Substitute | Use `74LCX244MTCX`; same octal non-inverting buffer function, pinout class and TSSOP-20 package. Recheck symbol pin mapping before release. |
| `ISO1042DWR` | Accept | Keep exact MPN and wide SOIC-16 DW footprint. |
| `ISO1410DW` | Accept | Keep exact MPN and wide SOIC-16 DW footprint after fixing its isolated power domain. |
| One `R05C1TF05S-R` | Increase quantity | Fit two independent modules, one per isolated bus domain. Keep VSEL tied to VOUT+ for 5 V output. |
| `FM25V02A-GTR` | Accept | Keep SOIC-8 **150 mil** footprint. |
| `W25Q128JVSIM` | Accept | Keep SOIC-8 **208 mil** footprint; it is not interchangeable with the F-RAM land pattern. |
| `CYN5040-22UH` | Replace and change footprint | Use `SRP7050WA-220M`, 22 uH, shielded, 5 A rated, 6.3 A saturation, AEC-Q200; use the manufacturer 7.9 mm x 7.3 mm land pattern. |
| `RYVP100V47UF8*10` | Replace | Use `EEE-FK1J470P`, 47 uF, 63 V, 8 mm SMD aluminum electrolytic. |
| Unspecified 100 uF capacitor at `U20` | Replace and rename | Use `EEE-FK1H101GP`, 100 uF, 50 V, 8 mm SMD aluminum electrolytic; annotate as `C`. |
| Generic 22 uF/10 V 1206 at `C36` | Replace | Use `GRM31CR71A226KE15L`, 22 uF, 10 V, X7R, 1206. |
| `CL31A226KAHNNNE` buck output capacitors | Replace and change footprint | Use three `GRM32ER71E226KE15L`, 22 uF, 25 V, X7R, 1210. Add the third capacitor close to the buck output return loop. |
| `CL21A225KBQNNNE` | Accept | Keep at the 24 V input only where its 50 V rating is maintained. |
| Generic 0805 `R22..R25` | Replace and change footprint | `MMA02040C1001FB300`, MELF 0204, 1 kohm, 0.4 W, pulse qualified. |
| Phoenix `1729144` four-position connectors | Keep as the preferred industrial part | The part is active and electrically suitable. DigiKey's live product page showed backorder status on 2026-07-22. For an immediate all-DigiKey order, use `691137710004` (5.00 mm pitch, 12-30 AWG) or `OSTTC042162` (5.08 mm pitch, 14-22 AWG) only after changing and verifying the manufacturer footprint; neither alternate is approved as a blind drop-in. |
| On-board CP2102N and USB connector | Optional, not present in submitted schematic | Do not include in the mandatory assembly BOM. Console access requires the external ST-Link VCP or a 3.3 V USB-UART adapter on the diagnostic header. |

## Released Active Parts

References below follow the submitted schematic where possible. Final
references shall be taken from the corrected, reannotated export.

| Submitted reference | Qty | Manufacturer part number | Package | Function | DigiKey stock observed | Approx. unit CAD | Procurement / datasheet |
|---|---:|---|---|---|---:|---:|---|
| U1 | 1 | `STM32F446VET6` | LQFP-100 | Main MCU | 413 | 14.31 | [DigiKey](https://www.digikey.ca/en/products/detail/stmicroelectronics/STM32F446VET6/5175961), [datasheet](https://www.st.com/resource/en/datasheet/stm32f446ze.pdf) |
| U6 | 1 | `LMR36510ADDAR` | HSOIC-8 PowerPAD | 24 V to 5 V buck | 4,979 | 4.33 | [DigiKey](https://www.digikey.ca/en/products/detail/texas-instruments/LMR36510ADDAR/11636562), [datasheet](https://www.ti.com/lit/ds/symlink/lmr36510.pdf) |
| U5 | 1 | `TLV76733DRVR` | WSON-6 | 5 V to 3.3 V LDO | 38,791 | 1.68 | [DigiKey](https://www.digikey.ca/en/products/detail/texas-instruments/TLV76733DRVR/10434657), [datasheet](https://www.ti.com/lit/ds/symlink/tlv767.pdf) |
| U16, U17 | 2 | `ISO1212DBQR` | SSOP-16 DBQ | Four isolated 24 V inputs | 66,000+ | 2.13 | [DigiKey](https://www.digikey.ca/en/products/detail/texas-instruments/ISO1212DBQR/7931888), [datasheet](https://www.ti.com/lit/ds/symlink/iso1211.pdf) |
| U19 | 1 | `DRV8803PWPR` | HTSSOP-16 PowerPAD | Two populated low-side outputs | 5,588 | 5.00 | [DigiKey](https://www.digikey.ca/en/products/detail/texas-instruments/DRV8803PWPR/3045971), [datasheet](https://www.ti.com/lit/ds/symlink/drv8803.pdf) |
| U15 | 1 | `TLV9002IPWR` | TSSOP-8 | Dual analog buffer | 488 | 1.10 | [DigiKey](https://www.digikey.ca/en/products/detail/texas-instruments/TLV9002IPWR/9608025), [datasheet](https://www.ti.com/lit/ds/symlink/tlv9002.pdf) |
| U21 | 1 | `74LCX244MTCX` | TSSOP-20 | Eight-channel PWM buffer | 47,140 | 1.23 | [DigiKey](https://www.digikey.ca/en/products/detail/onsemi/74LCX244MTCX/1626161), [datasheet](https://www.onsemi.com/pdf/datasheet/74lcx244-d.pdf) |
| U7 | 1 | `ISO1042DWR` | wide SOIC-16 DW | Isolated CAN transceiver | 1,973 | 8.23 | [DigiKey](https://www.digikey.ca/en/products/detail/texas-instruments/ISO1042DWR/9659610), [datasheet](https://www.ti.com/lit/ds/symlink/iso1042.pdf) |
| U18 | 1 | `ISO1410DW` | wide SOIC-16 DW | Isolated RS-485 transceiver | 826 | 9.85 | [DigiKey](https://www.digikey.ca/en/products/detail/texas-instruments/ISO1410DW/9860785), [datasheet](https://www.ti.com/lit/ds/symlink/iso1410.pdf) |
| U8 plus new isolated supply | 2 | `R05C1TF05S-R` | 12-pad LGA, 5 mm x 4 mm | Independent CAN and RS-485 isolated 5 V supplies | 7,053 | 3.27 | [DigiKey](https://www.digikey.ca/en/products/detail/recom-power/R05C1TF05S-R/22486808), [datasheet](https://recom-power.com/pdf/Econoline/RxxC1TFxxS.pdf) |
| U10 | 1 | `FM25V02A-GTR` | SOIC-8, 150 mil | 32 KiB SPI F-RAM | 13,933 | 15.61 | [DigiKey](https://www.digikey.ca/en/products/detail/infineon-technologies/FM25V02A-GTR/5977808), [datasheet](https://www.infineon.com/assets/row/public/documents/10/49/infineon-fm25v02a-256-kbit-32k-8-serial-spi-f-ram-datasheet-en.pdf) |
| U11 | 1 | `W25Q128JVSIM` | SOIC-8, 208 mil | 16 MiB SPI NOR | 37,186 | 4.64 | [DigiKey](https://www.digikey.ca/en/products/detail/winbond-electronics/W25Q128JVSIM/6819721), [datasheet](https://www.winbond.com/resource-files/w25q128jv%20revf%2003272018%20plus.pdf) |

Approximate active-part subtotal after correction: **CAD 76.78**.

## Released Connector Plan

| Corrected reference group | Qty | Manufacturer part number | Use | Procurement note |
|---|---:|---|---|---|
| CN1 | 1 | `1729128` | 24 V input, two-position 5.08 mm | [DigiKey](https://www.digikey.ca/en/products/detail/phoenix-contact/1729128/260615) |
| CN2, CN3, CN4, CN7, CN8, CN11 | 6 | `1729144` preferred; `691137710004` or `OSTTC042162` alternate | Four-position CAN, analog, RS-485, output and spare ports | [Phoenix/DigiKey](https://www.digikey.ca/en/products/detail/phoenix-contact/1729144/260617), [Wurth/DigiKey](https://www.digikey.ca/en/products/detail/w%C3%BCrth-elektronik/691137710004/6644053), [On-Shore/DigiKey](https://www.digikey.ca/en/products/detail/on-shore-technology-inc/OSTTC042162/614560). Phoenix accepts 14-30 AWG and may be backordered. Wurth accepts 12-30 AWG but uses 5.00 mm pitch. On-Shore uses 5.08 mm pitch but is specified for 14-22 AWG. Every option requires its exact verified footprint and courtyard. |
| CN5, CN9, CN10 | 3 | `1729157` | Five-position 5.08 mm: digital inputs and two PWM groups | [DigiKey](https://www.digikey.ca/en/products/detail/phoenix-contact/1729157/260618) |
| Diagnostic header | 1 | `68000-110HLF` | 1 x 10 external ST-Link/UART header | [DigiKey](https://www.digikey.ca/en/products/detail/amphenol-cs-fci/68000-110HLF/1878503) |
| BOOT0 and termination selectors | as required | `68000-102HLF` plus removable shunt | 1 x 2 configuration headers | [DigiKey search](https://www.digikey.ca/en/products?keywords=68000-102HLF) |

Remove submitted `CN6`, `CN12` and `CN13` after consolidating the digital-input
and PWM connectors. External PWM names should be made unambiguous: preferably
map TIM8 channels to PWM1..PWM4 and TIM1 channels to PWM5..PWM8 to match the
current firmware channel order.

## Mandatory Power, Protection and Magnetics

| Qty | Manufacturer part number | Rating / function | Procurement |
|---:|---|---|---|
| 1 | `60R300XF` | 3 A hold, 60 V main input PTC | [DigiKey](https://www.digikey.ca/en/products/detail/littelfuse-inc/60R300XF/253207) |
| 2 | `0ZCF0050FF2C` preferred; `2920L050DR` approved alternate | 500 mA hold, 60 V independent output-feed PTCs, 2920 SMD | [Bel/DigiKey](https://www.digikey.ca/en/products/detail/bel-fuse-inc/0ZCF0050FF2C/4156085), [Littelfuse/DigiKey](https://www.digikey.ca/en/products/detail/littelfuse-inc/2920L050DR/1211337). Verify the selected manufacturer's 2920 land pattern before release. |
| 1 | `0ZCJ0005FF2E` | 50 mA hold, 60 V 4-20 mA miswire limiter | [DigiKey](https://www.digikey.ca/en/products/detail/bel-fuse-inc/0ZCJ0005FF2E/4156127) |
| 1 | `STPS3H100U` | 3 A, 100 V reverse-polarity Schottky | [DigiKey](https://www.digikey.ca/en/products/detail/stmicroelectronics/STPS3H100U/2236916) |
| 1 | `SMBJ33A` | 33 V protected-24 V TVS | [DigiKey](https://www.digikey.ca/en/products/detail/littelfuse-inc/SMBJ33A/286007) |
| 1 | `SMBJ12A-Q` | 0-10 V field-input TVS | [DigiKey](https://www.digikey.ca/en/products/detail/bourns-inc/SMBJ12A-Q/8276007) |
| 1 | `SMBJ5.0A` | 4-20 mA shunt-side TVS | [DigiKey](https://www.digikey.ca/en/products/detail/littelfuse-inc/SMBJ5-0A/285950) |
| 4 | `BAS70H,115` | Low-leakage analog rail clamps | [DigiKey search](https://www.digikey.ca/en/products?keywords=BAS70H%2C115) |
| 1 | `SM24CANB-02HTG` | CAN line TVS | [DigiKey](https://www.digikey.ca/en/products/detail/littelfuse-inc/SM24CANB-02HTG/5048174) |
| 1 | `PSM712-LF-T7` | RS-485 asymmetric TVS | [DigiKey](https://www.digikey.ca/en/products/detail/umw/PSM712-LF-T7/16705900) |
| 1 | `SRP7050WA-220M` | 22 uH, 5 A shielded buck inductor | [DigiKey](https://www.digikey.ca/en/products/detail/bourns-inc/SRP7050WA-220M/18674496), [datasheet](https://www.bourns.com/docs/product-datasheets/srp7050wa.pdf) |
| 1 | `BLM18PG221SN1D` | Analog-rail ferrite bead | [DigiKey](https://www.digikey.ca/en/products/detail/murata-electronics/BLM18PG221SN1D/1948348) |
| 1 | `ACT45B-510-2P-TL003` | CAN common-mode choke | [DigiKey](https://www.digikey.ca/en/products/detail/tdk-corporation/ACT45B-510-2P-TL003/1950642) |

## Mandatory Capacitor Replacements

| Qty | Manufacturer part number | Value / rating | Use | Procurement |
|---:|---|---|---|---|
| 1 | `EEE-FK1J470P` | 47 uF, 63 V aluminum | Protected 24 V input bulk | [DigiKey](https://www.digikey.ca/en/products/detail/panasonic-electronic-components/EEE-FK1J470P/765992) |
| 1 | `EEE-FK1H101GP` | 100 uF, 50 V aluminum | DRV8803 VM bulk | [DigiKey](https://www.digikey.ca/en/products/detail/panasonic-industry/EEE-FK1H101GP/1014297) |
| 3 | `GRM32ER71E226KE15L` | 22 uF, 25 V, X7R, 1210 | Buck 5 V output bank | [DigiKey search](https://www.digikey.ca/en/products?keywords=GRM32ER71E226KE15L) |
| 1 | `GRM31CR71A226KE15L` | 22 uF, 10 V, X7R, 1206 | Low-voltage local bulk at submitted `C36` | [DigiKey](https://www.digikey.ca/en/products/detail/murata-electronics/GRM31CR71A226KE15L/2039036) |
| 1 | `C0805C472K1RECAUTO` preferred for hand assembly; `GRM188R72A472KA01D` approved 0603 alternate | 4.7 nF, 100 V, X7R, 0805 preferred | CAN split-termination midpoint | [KEMET/DigiKey](https://www.digikey.ca/en/products/detail/kemet/C0805C472K1RECAUTO/8646731), [Murata/DigiKey](https://www.digikey.ca/en/products/detail/murata-electronics/GRM188R72A472KA01D/5251361) |

Other decoupling capacitors may remain in the submitted Samsung/Murata
families only when the exact MPN, dielectric, voltage rating and package are
present in the active BOM. Effective capacitance under DC bias must be checked
for the buck, LDO, isolated-converter and MCU VCAP networks.

## Mandatory Precision and Safety Resistors

| Qty | Manufacturer part number | Function | Procurement |
|---:|---|---|---|
| 4 | `MMA02040C1001FB300` | 1 kohm, 0.4 W MELF ISO1212 pulse resistors | [DigiKey](https://www.digikey.ca/en/products/detail/vishay/MMA02040C1001FB300/2000898) |
| 1 | `RT1206BRD07100KL` | 100 kohm, 0.1% 0-10 V divider top | [DigiKey search](https://www.digikey.ca/en/products?keywords=RT1206BRD07100KL) |
| 1 | `RT1206BRD0733K2L`; `TNPW120633K2BEEA` approved alternate | 33.2 kohm, 0.1%, maximum 25 ppm/degree C, 1206; 0-10 V divider bottom | [Vishay/DigiKey](https://www.digikey.ca/en/products/detail/vishay-dale/TNPW120633K2BEEA/1608025), [Vishay datasheet](https://www.vishay.com/docs/28758/tnpw_e3.pdf) |
| 1 | `RT1206BRD07120RL` | 120 ohm, 0.1% 4-20 mA Kelvin shunt | [DigiKey search](https://www.digikey.ca/en/products?keywords=RT1206BRD07120RL) |
| 2 | `RT0603BRD0760R4L` | 60.4 ohm, 0.1% CAN split termination | [DigiKey search](https://www.digikey.ca/en/products?keywords=RT0603BRD0760R4L) |
| 1 | `RC0805FR-0724K9L` | 24.9 kohm buck feedback resistor; annotate as `R` | [DigiKey search](https://www.digikey.ca/en/products?keywords=RC0805FR-0724K9L) |
| 8 | Yageo `RC0603FR-07100KL` or equivalent | 100 kohm PWM buffer input pulldowns | [DigiKey search](https://www.digikey.ca/en/products?keywords=RC0603FR-07100KL) |

Ordinary 1% resistors may use the Yageo `RC0603FR-07xxxxL` family. The active
BOM shall contain a complete exact MPN; value-only or supplier-internal LCSC
codes are not acceptable for procurement release.

## Configuration and DNP Options

| Option | Default population | Rule |
|---|---|---|
| CAN split termination | Jumper open / termination inactive | Enable only when this node is at one physical end of the CAN cable. |
| RS-485 120 ohm termination | Jumper open / resistor inactive | Enable only when this node is at one physical end of the RS-485 cable. Do not add default bias resistors around ISO1410. |
| RS-485 common-mode choke footprint | DNP | Populate only after signal-integrity and EMC comparison. |
| Chassis-to-domain RC/Y capacitors | DNP | Select only after enclosure, isolation working-voltage and EMC review. |
| HSE/LSE crystals and load capacitors | DNP | Current firmware profile uses internal oscillators. |
| DRV8803 OUT3/OUT4 | DNP and not routed to the connector | Two-channel populated baseline. |
| On-board CP2102N/USB-C | Optional variant only | Requires a separate reviewed schematic/layout option; not part of this submission. |

## Budget Estimate After Corrections

| Group | Estimated CAD |
|---|---:|
| Active ICs and two isolated power modules | 76.78 |
| Connectors, headers, switches and LEDs | 31-43, depending on four-position terminal choice |
| Power, protection and magnetics | 17-20 |
| Capacitors, resistors, links and assembly spares | 30-34 |
| **Estimated controller-electronics total** | **155-174** |

This remains within the CAD 150-200 component target, excluding fabrication,
assembly, tax and shipping. Do not purchase the complete set until the corrected
exports pass the release checklist.

## Procurement Release Checklist

1. Apply every `BOM-CR-*` correction and run Altium ERC.
2. Reannotate the schematic and export a new PDF, netlist and active BOM.
3. Verify that no net connects controller `GND/+3V3`, `CAN_GND/CAN_5V_ISO`,
   `RS485_GND/RS485_5V_ISO`, `AGND` or `CHASSIS` except through an explicitly
   documented component.
4. Verify the ISO1042 and ISO1410 bus-side supply pins and returns directly
   against their datasheets.
5. Confirm `W25Q128JVSIM` 208-mil and `FM25V02A-GTR` 150-mil use different
   footprints.
6. Import or independently verify manufacturer footprints for the R05 modules,
   MELF pulse resistors, replacement inductor, terminal blocks and PowerPAD ICs.
7. Recheck every exact MPN, stock, lifecycle state, quantity, MOQ and cut-tape
   availability at DigiKey Canada.
8. Supply the Altium PCB document for creepage, clearance, return-current,
   thermal, protection-placement and connector-access review.
9. Do not order the PCB until schematic ERC, net audit, footprint audit,
   isolation review and PCB layout review all pass.
