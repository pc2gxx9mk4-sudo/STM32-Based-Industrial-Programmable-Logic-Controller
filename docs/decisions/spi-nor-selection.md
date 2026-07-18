# SPI NOR Device Selection

## Decision Status

Status: APPROVED FOR SOFTWARE BASELINE; SCHEMATIC AND HIL PENDING

Decision date: 2026-07-18

Selected ordering code: `W25Q128JVSIQ`

## Decision

Use the Winbond `W25Q128JVSIQ` as the baseline staged-image memory for the
custom controller PCB. It is a 128-Mbit (16 MiB) 3 V SPI NOR flash in an
SOIC-8 208-mil package with an industrial -40 to +85 degrees Celsius rating.
The firmware baseline uses standard single-bit SPI mode 0 and does not enable
Quad SPI.

This part shares SPI2 with the F-RAM and has an independent, externally biased
chip select. Selecting this memory does not approve a bootloader, image format,
update transport, or PCB release.

## Selection Evidence

Evidence checked on 2026-07-18:

- Winbond lists the W25Q128JV family and provides a current manufacturer
  datasheet.
- The manufacturer specifies 16 MiB capacity, 2.7-3.6 V operation, mode 0 and
  mode 3 support, a 256-byte page, 4 KiB sectors, and at least 100,000
  program/erase cycles per sector.
- The selected `SIQ` ordering code is SOIC-8 208 mil, industrial temperature,
  and supplied in tubes.
- DigiKey Canada listed the exact ordering code Active, with approximately
  27,771 units in stock at about CAD 6.35 each.

Inventory and price are time-dependent evidence, not a purchasing guarantee.
They shall be rechecked at schematic freeze and immediately before ordering.

## Capacity and Timing Rationale

The STM32F446RE contains 512 KiB of internal Flash. A 16 MiB external memory
provides sufficient space for two future staged-image banks, metadata,
signatures, and rollback evidence without making the bootloader layout part of
this device-driver decision.

The device specifies a maximum page-program time of 3 ms and a maximum 4 KiB
sector-erase time of 400 ms. Firmware therefore must start write operations and
poll status cooperatively. A single blocking erase call is prohibited.

## Frozen Electrical Interface

| NOR pin | Signal | Controller connection | Requirement |
|---:|---|---|---|
| 1 | active-low CS | PC4 `NOR_CS` | 10 kOhm pull-up to 3.3 V |
| 2 | DO/IO1 | PB14 SPI2_MISO | Shared SPI2 input |
| 3 | active-low WP/IO2 | 3.3 V | 10 kOhm pull-up; Quad SPI is not used |
| 4 | GND | logic ground | Short return to local decoupling |
| 5 | DI/IO0 | PB15 SPI2_MOSI | Shared SPI2 output |
| 6 | CLK | PB13 SPI2_SCK | SPI mode 0 |
| 7 | active-low HOLD or RESET/IO3 | 3.3 V | 10 kOhm pull-up; function is unused |
| 8 | VCC | 3.3 V | 100 nF X7R plus 1 uF local bulk decoupling |

The board may include 22-33 Ohm source-series resistor footprints on SCK and
MOSI. Population values require routed-board signal-integrity evidence.

## Software Identity and Safety Gate

The driver shall issue JEDEC ID (`0x9F`) and expect:

```text
EF 40 18
```

This identifies the supported Winbond 128-Mbit W25Q128JV device family. The
exact package and temperature ordering code remains a BOM and incoming-
inspection responsibility because JEDEC ID does not encode those attributes.

Initialization is read-only. It also checks status-register protection and
suspend state. An absent device, alternate identity, busy device, protected
array, or suspended operation leaves the device not ready without issuing
write enable, program, erase, or status-register-write commands.

## Rejected Alternatives

- Quad-SPI use: rejected for the baseline because the allocated SPI2 bus
  already satisfies capacity and throughput needs without consuming more pins.
- Unknown-brand or marketplace-only flash: rejected because traceability,
  datasheet stability, and authorized-distributor availability are required.
- Combining low-level flash access with the bootloader: rejected because media
  timing, image authenticity, rollback, and boot selection are separate safety
  and security responsibilities.
- Automatic clearing of protection bits: rejected because a diagnostic or
  substituted device must not silently change persistent protection state.

## Authoritative References

- [Winbond W25Q128JV documentation](https://www.winbond.com/hq/support/documentation/?__locale=en&line=/product/code-storage-flash/index.html&family=/product/code-storage-flash/qspi-nor/index.html&category=/.categories/resources/datasheet/&pno=W25Q128JV)
- [Winbond W25Q128JV datasheet](https://www.winbond-electronics.com/pdf-7d/w25q128jvsjq.pdf)
- [DigiKey Canada W25Q128JVSIQ listing](https://www.digikey.ca/en/products/detail/winbond-electronics/W25Q128JVSIQ/5803943)
