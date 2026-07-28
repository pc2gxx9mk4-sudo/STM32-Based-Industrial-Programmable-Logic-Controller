# RS-485 Physical-Layer Baseline Decision

## Status

Status: PROVISIONAL HARDWARE BASELINE

Inventory snapshot: 2026-07-17. Inventory is volatile and must be rechecked at
schematic freeze and immediately before procurement.

Project cost target: CAD 150–200 for the controller electronics BOM under the
provisional accounting basis in `docs/project-status.md`. Isolation and field
protection remain mandatory; lower-cost non-isolated substitutions are not
approved merely to meet the cost target.

## Decision

Use a separately powered isolated half-duplex RS-485 interface:

- TI `ISO1410DW` isolated 500 kbps transceiver;
- RECOM `R05CT05S-R` regulated 5 V-to-isolated-5 V DC/DC converter;
- Littelfuse `SM712-02HTG` RS-485 TVS array;
- Würth Elektronik `744205` optional 100 uH common-mode choke;
- switchable 120-ohm termination and optional single-location bias;
- three-position A/B/field-reference pluggable terminal connection.

The complete schematic, shield/chassis connection, creepage, clearances,
termination switch, connector part, and surge coordination remain PCB review
items.

## Selection Rationale

### ISO1410DW

The device is active, half-duplex, rated to 500 kbps, supports 1.71–5.5 V logic
supply, 3–5.5 V bus supply, open/short/idle failsafe, extended temperature,
and 5 kVrms isolation. The wide SOIC package supports a practical isolation
barrier. The 500 kbps slew-limited variant is preferred over faster variants
for a 38.4 kbps industrial bus.

Availability observed:

- DigiKey product page reported 776 in stock;
- Mouser and authorized-channel listings reported immediate stock.

Official reference: <https://www.ti.com/product/ISO1410>

### R05CT05S-R

This active regulated converter accepts the planned logic-side 5 V rail and
provides selectable isolated 5 V at up to 100 mA. It specifies 5 kVAC
reinforced isolation, low EMI, short-circuit protection, and -40°C operation.
The 100 mA output budget must be checked against worst-case transceiver,
termination and temperature current during schematic review.

Availability observed:

- DigiKey reported stocked product;
- Mouser reported stocked cut-tape availability.

Official reference:
<https://recom-power.com/en/products/dc-dc-converters/rec-p-R05CT05S-R.html>

### SM712-02HTG

The asymmetric TVS is intended for RS-485 common-mode ranges and protects both
bus conductors. Mouser reported immediate stock during the review, but the
available quantity was low and lead time was long. It is therefore a
procurement-risk item: no PCB release may assume future availability, and a
fully reviewed same-footprint alternate shall be qualified if stock is not
healthy at schematic freeze.

Official reference:
<https://www.littelfuse.com/products/overvoltage-protection/tvs-diode-arrays/general-purpose/sm712>

### 744205

The optional choke is stocked in high quantity and provides a 100 uH,
700 mA common-mode element. It is not automatically populated: differential
signal integrity and surge/EMC evidence decide final population.

Distributor reference:
<https://www.mouser.com/en/ProductDetail/Wurth-Elektronik/744205>

## Logical Connections

The future schematic shall implement this signal intent:

```text
STM32 3.3 V domain                     isolated field domain

PC10 USART3_TX  -> ISO1410 D       ISO1410 A/B -> protection -> connector
PC11 USART3_RX  <- ISO1410 R
PC12            -> ISO1410 DE and active-low /RE tied directly
                   Low = driver disabled / receiver enabled
                   High = driver enabled / receiver disabled
logic 5 V/GND   -> isolated DC/DC -> isolated 5 V/GND2
```

The exact ISO1410 pin numbers and truth table shall be checked during schematic
capture. DE and active-low receiver-enable are directly tied; no inverter is
used. The text above is a functional statement, not a pin-number substitute
for the datasheet.

## Reset and Fault Policy

- External pull-down holds DE/nRE control Low while the MCU is reset.
- Firmware writes PC12 Low before enabling receive interrupts.
- UART error, TX start failure, and shutdown write Low immediately.
- Termination is populated only at physical bus ends.
- Bias is fitted at one controlled location only.
- Field reference is not logic ground across the isolation barrier.
- Cable shield treatment is decided with enclosure/PE architecture.

## Procurement Gate

Stock counts are evidence only for the date above. Before ordering PCBs or
parts, verify:

1. manufacturer lifecycle is Active;
2. stock exists at two authorized channels or an approved alternate exists;
3. orderable suffix, package, temperature grade and footprint match;
4. no PCN/EOL notice invalidates the selected device;
5. minimum order quantity and reel/cut-tape availability fit the build;
6. all protection, termination, connector and isolated-power parts are checked
   as a complete BOM, not only the transceiver.
