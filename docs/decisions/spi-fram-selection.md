# SPI F-RAM Device Selection

## Decision Status

Status: APPROVED FOR SOFTWARE BASELINE; SCHEMATIC AND HIL PENDING

Decision date: 2026-07-17

Selected ordering code: `CY15B256Q-SXE`

## Decision

Use the Infineon `CY15B256Q-SXE` as the baseline nonvolatile F-RAM for the
custom controller PCB. It is a 256-Kbit (32 KiB) SPI F-RAM in an SOIC-8
package, operated from the controller 3.3 V rail in SPI mode 0.

This selection is separate from the future SPI NOR device. The two memories
share SPI2 signals and use independent, externally biased chip selects.

## Selection Evidence

Evidence checked on 2026-07-17:

- Infineon marks the device active and preferred, with planned availability
  through at least 2033.
- The manufacturer specifies 32 KiB, 33 MHz SPI, 2.7-3.6 V operation,
  -40 to +125 degrees Celsius, mode 0/mode 3 support, 10^13 read/write
  endurance, and 121-year retention at 85 degrees Celsius.
- Mouser Canada listed 1,595 units in stock at approximately CAD 17.48 each.
- The SOIC-8 tube ordering code is suitable for prototype hand assembly and
  inspection.

Inventory and price are time-dependent evidence, not a purchasing guarantee.
They shall be rechecked at schematic freeze and immediately before ordering.

## Capacity Rationale

The 32 KiB capacity supports the frozen allocation:

- two independent 256-byte configuration slots;
- reserved versioned metadata and persistent-counter space;
- a dedicated destructive HIL scratch block; and
- 28 KiB reserved for a later persistent fault-history journal.

A 2 KiB part would reduce unit cost but would force fault-history capacity and
format decisions into the configuration module. Multi-megabit F-RAM parts are
not justified for configuration and fault metadata and would consume too much
of the CAD 150-200 electronics budget.

## Frozen Electrical Interface

| F-RAM pin | Signal | Controller connection | Requirement |
|---:|---|---|---|
| 1 | active-low CS | PA4 `FRAM_CS` | 10 kOhm pull-up to 3.3 V |
| 2 | SO | PB14 SPI2_MISO | Shared SPI2 input |
| 3 | active-low WP | 3.3 V | Tie high because runtime writes are required |
| 4 | VSS | logic ground | Short return to decoupling capacitor |
| 5 | SI | PB15 SPI2_MOSI | Shared SPI2 output |
| 6 | SCK | PB13 SPI2_SCK | SPI mode 0 |
| 7 | active-low HOLD | 3.3 V | Tie high; HOLD is not used |
| 8 | VDD | 3.3 V | 100 nF X7R at pins 8/4 |

The board may add 22-33 Ohm source-series resistor footprints on SCK and MOSI
if layout review requires edge damping. Their population value is determined
from the routed PCB and signal-integrity evidence, not assumed here.

## Software Identity Gate

The driver shall issue RDID (`0x9F`) before permitting reads or writes. The
expected nine bytes are:

```text
7F 7F 7F 7F 7F 7F C2 22 88
```

An absent device, floating MISO, alternate part, or unexpected revision shall
leave persistence not ready and shall not issue WREN or WRITE.

## Rejected Alternatives

- I2C F-RAM: rejected because the pin plan already reserves SPI2 for both
  external memories and SPI provides deterministic shared-bus ownership.
- `CY15B256Q-SXA`: electrically suitable but only rated to +85 degrees
  Celsius and observed with weaker normal-stock availability.
- 4-Mbit `CY15B104Q`: excessive cost/capacity for controller metadata; the
  observed legacy ordering code was also marked NRND by the distributor.
- Marketplace-only or unknown-brand parts: rejected for traceability and
  counterfeit risk.

## Authoritative References

- [Infineon CY15B256Q-SXE product page](https://www.infineon.com/part/CY15B256Q-SXE)
- [Infineon CY15B256Q datasheet](https://www.infineon.com/assets/row/public/documents/10/49/infineon-cy15b256q-256-kbit-32k-x-8-automotive-e-serial-spi-f-ram-datasheet-en-09018a90808bc6bf.pdf)
- [Mouser Canada SPI F-RAM listing](https://www.mouser.ca/c/semiconductors/memory-ics/f-ram/?interface%20type=SPI)
