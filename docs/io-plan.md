# Industrial Controller I/O Plan

## Development Target

The development target is an STM32-based industrial embedded controller.
The initial firmware runs on the NUCLEO-F446RE. The final PCB MCU selection
will be reviewed after the peripheral, flash, RAM, and bootloader requirements
have been finalized.

## Planned Inputs

- 4 protected 24 V digital inputs
- 1 dedicated interlock input among the digital inputs
- 1 analog 0–10 V input
- 1 analog 4–20 mA input
- 1 service/boot button
- 1 hardware reset input

## Planned Outputs

- 2 protected 24 V low-side digital outputs
- 1 buffered PWM control output
- Status LED
- Fault LED

## Communication Interfaces

- 1 CAN 2.0B interface
- 1 half-duplex RS-485 interface supporting Modbus RTU
- 1 UART/USB diagnostic console
- 1 SWD programming and debugging interface

## External Storage

- SPI FRAM for configuration, counters, and persistent fault history
- QSPI or SPI NOR Flash for staged firmware images and recovery

## Required Internal Peripherals

- 2 ADC channels
- 1 advanced or general-purpose timer PWM channel
- 1 CAN controller
- 2 USART/UART peripherals
- 1 SPI interface for FRAM
- 1 QSPI or additional SPI interface for firmware storage
- GPIO for RS-485 direction control
- GPIO for chip-select signals
- IWDG
- CRC peripheral where practical

## Design Constraints

- The control PCB shall not directly drive a high-power motor.
- High-current loads shall be controlled through protected output stages,
  contactors, relays, or external motor drives.
- Communication, storage, ADC, and PWM pins shall be allocated before
  schematic design begins.
- PCB ordering shall not occur until schematic, power, pin-allocation,
  protection, footprint, and design-rule reviews are complete.


# Industrial Controller Pin Plan

## Document Status

Status: PROVISIONAL

This document controls MCU pin allocation for the development board and
future custom PCB.

No final PCB schematic shall be started until all required functions have
an assigned MCU peripheral and pin, and STM32CubeMX reports no conflicts.

## Candidate MCU

Current development MCU:

- STM32F446RET6
- LQFP64 package
- 512 KB internal Flash
- 128 KB SRAM

The final PCB MCU selection is not yet frozen.

The MCU selection shall be reviewed again after:

- Complete pin allocation
- Bootloader memory budgeting
- Application Flash budgeting
- RAM budgeting
- External storage selection

## Current Development-Board Allocations

| Function | Peripheral | MCU pin | Status | Notes |
|---|---|---:|---|---|
| UART diagnostic TX | USART2_TX | PA2 | FIXED | ST-Link virtual COM |
| UART diagnostic RX | USART2_RX | PA3 | FIXED | ST-Link virtual COM |
| Status LED | GPIO output | PA5 | FIXED | Nucleo LD2 |
| Safety input | GPIO input | PC13 | FIXED | Nucleo USER button, active-low |
| SWD data | SWDIO | PA13 | RESERVED | Programming/debugging |
| SWD clock | SWCLK | PA14 | RESERVED | Programming/debugging |
| Hardware reset | NRST | NRST | RESERVED | Must remain accessible |

## Required Final-PCB Peripheral Allocation

| Function | Required peripheral | Proposed pin(s) | Status |
|---|---|---|---|
| Analog input 0–10 V | ADC1_IN0 | PA0 | PROVISIONAL |
| Analog input 4–20 mA | ADC channel | TBD | UNALLOCATED |
| CAN receive | CAN1_RX | PB8 | PROVISIONAL |
| CAN transmit | CAN1_TX | PB9 | PROVISIONAL |
| Modbus receive | USART RX | TBD | UNALLOCATED |
| Modbus transmit | USART TX | TBD | UNALLOCATED |
| RS-485 direction | GPIO output | TBD | UNALLOCATED |
| FRAM clock | SPI_SCK | TBD | UNALLOCATED |
| FRAM data output | SPI_MOSI | TBD | UNALLOCATED |
| FRAM data input | SPI_MISO | TBD | UNALLOCATED |
| FRAM chip select | GPIO output | TBD | UNALLOCATED |
| Firmware Flash clock | SPI_SCK | TBD | UNALLOCATED |
| Firmware Flash data output | SPI_MOSI | TBD | UNALLOCATED |
| Firmware Flash data input | SPI_MISO | TBD | UNALLOCATED |
| Firmware Flash chip select | GPIO output | TBD | UNALLOCATED |
| PWM control output | Timer PWM channel | TBD | UNALLOCATED |
| Digital input 1 | GPIO input | TBD | UNALLOCATED |
| Digital input 2 | GPIO input | TBD | UNALLOCATED |
| Digital input 3 | GPIO input | TBD | UNALLOCATED |
| Digital input 4 | GPIO input | TBD | UNALLOCATED |
| Digital output 1 | GPIO output | TBD | UNALLOCATED |
| Digital output 2 | GPIO output | TBD | UNALLOCATED |
| Fault LED | GPIO output | TBD | UNALLOCATED |
| Service/boot button | GPIO input | TBD | UNALLOCATED |
| Prototype controlled output | GPIO output | PC7 | Arduino D9 | PROVISIONAL |

## External Storage Baseline

### SPI FRAM

Purpose:

- Persistent fault history
- Configuration parameters
- Runtime counters
- Recovery metadata

### SPI NOR Flash

Purpose:

- Staged firmware image
- Firmware CRC and metadata
- Optional previous firmware image
- Bootloader recovery source

The initial baseline uses standard SPI NOR instead of depending on the
limited Quad-SPI capability of the LQFP64 package.

FRAM and NOR Flash may share one SPI bus only if:

- Each device has an independent chip-select signal
- SPI mode compatibility is verified
- Bus speed is changed safely per device
- Startup chip-select levels prevent unintended writes

The shared-bus decision is not yet approved.

## Allocation Rules

1. PA13 and PA14 shall remain reserved for SWD.
2. NRST shall remain accessible through a test point or connector.
3. No 24 V signal shall connect directly to an MCU pin.
4. Analog inputs require protection, filtering, and scaling before the ADC.
5. Digital industrial inputs require a protected input front end.
6. Digital outputs require external transistor or driver stages.
7. CAN requires an external CAN transceiver.
8. Modbus RTU requires an external half-duplex RS-485 transceiver.
9. Communication pins shall be confirmed in STM32CubeMX before schematic use.
10. No pin shall be allocated only from memory or assumption.
11. Bootloader-related pins shall not conflict with SWD or startup straps.
12. All unused external chip-select signals shall have safe default levels.

## Design Review Gate

The pin plan may be marked APPROVED only when:

- Every required function is allocated
- STM32CubeMX reports no peripheral conflicts
- ADC channels use analog-capable pins
- CAN pins use valid alternate functions
- USART pins use valid alternate functions
- PWM uses a valid timer channel
- SPI assignments are verified
- SWD and NRST remain available
- Boot and reset behavior remain valid
- The selected package exposes every assigned pin

### CAN1 Allocation Note

CAN1 is provisionally assigned to PB8/PB9.

- PB8: CAN1_RX
- PB9: CAN1_TX
- NUCLEO-F446RE connector access: D15/D14
- I2C1 on PB8/PB9 is intentionally unavailable while CAN1 uses these pins.
- An external CAN transceiver is required between the MCU and CANH/CANL.
- PA11/PA12 remain unallocated to preserve the option for USB functionality.

### Development-Board Analog Allocation

| Function | Peripheral | MCU pin | Board connector | Status |
|---|---|---|---|---|
| Prototype analog input | ADC1_IN0 | PA0 | CN8 A0 | PROVISIONAL |

The development-board analog input uses single-shot, interrupt-driven ADC
conversion. The input is sampled by software every 10 milliseconds.

Only signals between GND and the board's 3.3 V analog supply range may be
connected directly to PA0. Industrial 0–10 V and 4–20 mA signals require the
future protected analog front end.