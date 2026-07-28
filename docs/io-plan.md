# Industrial Controller I/O and Pin Plan

## Document Status

Status: CURRENT-BOARD PROFILE IMPLEMENTED; CUSTOM-PCB REVIEW PENDING

This document controls the provisional STM32F446RET6 LQFP64 allocation for the
current NUCLEO-F446RE and a future custom PCB. It does not approve a schematic
or PCB for manufacture.

The current repository contains the user-generated TIM8_CH1–CH4 profile on
PC6–PC9. TIM1 is disabled, PA8 is unassigned, and `OUTPUT_ENABLE` is on PB5.
The generated result and target register state passed the safe review recorded
in `docs/test-results/io-pwm-allocation-2026-07-17.md`.

The current profile also contains the user-generated SPI2 storage bus on
PB13/PB14/PB15, with PA4 `FRAM_CS` and PC4 `NOR_CS` initialized High. The
generated profile is conflict-free and target-boot verified. No physical
F-RAM or NOR device is fitted to the NUCLEO board.

CubeMX omitted SPI2 from its `ProjectManager.functionlistsort` metadata even
though the `.ioc` peripheral/pin records, generated `spi.c/.h`, generated
`MX_SPI2_Init()` call, and CMake source lists are all present. The stale
ordering metadata was recorded rather than hand-edited and must be rechecked
after future generation.

## Product I/O Scope

### Inputs

- Four protected 24 V digital inputs, including one dedicated interlock
- One protected 0–10 V analog input
- One protected 4–20 mA analog input
- One service/boot button
- Hardware reset

### Outputs

- Two protected 24 V low-side digital outputs
- Eight allocated buffered PWM control signals in two four-channel banks
- Status LED
- Fault LED

The number of PWM buffer circuits populated on the custom PCB remains an
electrical, cost, and connector decision. Unbuffered MCU pins are not approved
as externally accessible industrial outputs.

### Communication and Storage

- CAN 2.0B
- Half-duplex RS-485 / Modbus RTU
- USART2 diagnostic console through a UART-to-USB bridge
- SWD/SWO
- Shared SPI2 bus for FRAM and SPI NOR with independent chip selects

## Candidate MCU

- STM32F446RET6
- LQFP64 package
- 512 KiB internal Flash
- 128 KiB SRAM plus device-specific backup SRAM resources

The MCU selection remains provisional until bootloader, application memory,
external storage, protection, and complete schematic reviews are closed.

## Hardware Profiles

### Current development board

Profile: `NUCLEO_F446RE_DAMAGED_PA8`

PA8 is physically forced to ground on this specific board. It is unavailable
for PWM or any driven output. The current profile shall disable TIM1 and leave
PA8 unassigned/reset state.

The current board retains:

| Function | Peripheral | Pin | Board access | Status |
|---|---|---:|---|---|
| Diagnostic TX | USART2_TX | PA2 | ST-Link VCP | FIXED |
| Diagnostic RX | USART2_RX | PA3 | ST-Link VCP | FIXED |
| Status LED | GPIO | PA5 | LD2 | FIXED |
| Safety input | GPIO input | PC13 | B1 USER | FIXED FOR DEVELOPMENT |
| Prototype analog | ADC1_IN0 | PA0 | A0 | FIXED FOR DEVELOPMENT |
| CAN receive | CAN1_RX | PB8 | D15 / CN10 pin 3 | FIXED |
| CAN transmit | CAN1_TX | PB9 | D14 / CN10 pin 5 | FIXED |
| SWD data | SWDIO | PA13 | ST-Link | RESERVED |
| SWD clock | SWCLK | PA14 | ST-Link | RESERVED |
| Trace output | SWO | PB3 | ST-Link | RESERVED |
| Hardware reset | NRST | NRST | RESET | RESERVED |

### Intended current-board PWM mapping

| Logical channel | Peripheral | Pin | Board access | Status |
|---:|---|---:|---|---|
| 0 | TIM8_CH1 | PC6 | CN10 pin 4 | IMPLEMENTED |
| 1 | TIM8_CH2 | PC7 | D9 / CN10 pin 19 | IMPLEMENTED |
| 2 | TIM8_CH3 | PC8 | CN10 pin 2 | IMPLEMENTED |
| 3 | TIM8_CH4 | PC9 | CN10 pin 1 | IMPLEMENTED |

PC7 is assigned to TIM8_CH2. The `OUTPUT_ENABLE` generated label is assigned
to PB5/Arduino D4 with initial output level Low.

The generated diff and target diagnostic confirm that PA8 is no longer an
output and TIM1 is disabled. Nonzero waveform testing still requires a
controlled, no-load or current-limited HIL setup.

### Future custom PCB

Profile: `STM32F446RE_CUSTOM_PCB`

The future board may use PA8 because its MCU and routing will be known good. It
uses the same TIM8 bank as the development profile and adds TIM1 as the second
bank.

## Frozen Future-PCB Function Allocation

### Analog and digital inputs

| Function | Peripheral | Pin | Status | Notes |
|---|---|---:|---|---|
| 0–10 V input | ADC1_IN0 | PA0 | ALLOCATED | Protected/scaled front end required |
| 4–20 mA input | ADC1_IN1 | PA1 | ALLOCATED | Shunt/protection/scaling review required |
| Digital input 1 / interlock | GPIO input | PC0 | ALLOCATED | Dedicated safety semantics |
| Digital input 2 | GPIO input | PC1 | ALLOCATED | Protected 24 V front end |
| Digital input 3 | GPIO input | PC2 | ALLOCATED | Protected 24 V front end |
| Digital input 4 | GPIO input | PC3 | ALLOCATED | Protected 24 V front end |
| Service button | GPIO input | PC13 | ALLOCATED | Low-drive-domain pin used only as input |
| Hardware reset | NRST | NRST | RESERVED | Connector and test point required |

The preliminary protected-input baseline uses two ISO1212 dual-channel
isolated receivers. PC0 is healthy-high/trip-low at the MCU logic boundary;
PC1–PC3 are active-high general inputs. IEC 61131-2 type and external component
values remain schematic review gates. The current NUCLEO profile still uses
only PC13/B1 and does not configure or read PC0–PC3.

The preliminary analog-input baseline uses a protected approximately 4:1
divider and one TLV9002 buffer channel for PA0, plus a precision 120 Ohm shunt
and the second TLV9002 buffer channel for PA1. This shared-ground baseline is
provisional until the field-return and isolation gate is closed. Protection,
RC values, tolerances and calibration are not schematic-approved. The current
NUCLEO profile still configures only PA0.

### Digital and PWM outputs

| Function | Peripheral | Pin | Status | Notes |
|---|---|---:|---|---|
| Low-side driver fault | GPIO EXTI input | PB4 | ALLOCATED | DRV8803 common active-low nFAULT; future profile only |
| Low-side driver disable | GPIO output | PB5 | ALLOCATED | DRV8803 nENBL; external pull-up makes reset state disabled |
| Low-side output 1 | GPIO output | PB6 | ALLOCATED | DRV8803 IN1; external pull-down |
| Low-side output 2 | GPIO output | PB7 | ALLOCATED | DRV8803 IN2; external pull-down |
| PWM 0 | TIM8_CH1 | PC6 | ALLOCATED | Bank A, shared frequency |
| PWM 1 | TIM8_CH2 | PC7 | ALLOCATED | Bank A, shared frequency |
| PWM 2 | TIM8_CH3 | PC8 | ALLOCATED | Bank A, shared frequency |
| PWM 3 | TIM8_CH4 | PC9 | ALLOCATED | Bank A, shared frequency |
| PWM 4 | TIM1_CH1 | PA8 | ALLOCATED | Bank B, shared frequency |
| PWM 5 | TIM1_CH2 | PA9 | ALLOCATED | Bank B, shared frequency |
| PWM 6 | TIM1_CH3 | PA10 | ALLOCATED | Bank B, shared frequency |
| PWM 7 | TIM1_CH4 | PA11 | ALLOCATED | Bank B; VDDUSB-powered I/O |
| TIM8 hardware break | TIM8_BKIN | PA6 | RESERVED | Future driver fault/kill input |
| TIM1 hardware break | TIM1_BKIN | PB12 | RESERVED | Future driver fault/kill input |
| Status LED | GPIO output | PA5 | ALLOCATED | External LED on custom PCB |
| Fault LED | GPIO output | PC5 | ALLOCATED | External LED on custom PCB |

The two hardware BREAK pins are reservations, not enabled functions. Their
polarity, filter, pulls, source circuitry, and timer lock behavior require a
separate output-driver review.

PB6 and PB7 are timer-capable pins, but the baseline uses them as static
protected digital outputs. PB5 is the global active-low driver enable on the
future PCB; its external pull-up keeps the driver disabled across reset. PB4
captures the common active-low fault with a minimal EXTI latch. Optional TIM4
PWM operation is deferred until the external low-side driver bandwidth and
thermal behavior are known.

### Communication and debug

| Function | Peripheral | Pin | Status | Notes |
|---|---|---:|---|---|
| Diagnostic TX | USART2_TX | PA2 | FIXED | UART-to-USB bridge or service header |
| Diagnostic RX | USART2_RX | PA3 | FIXED | UART-to-USB bridge or service header |
| CAN receive | CAN1_RX | PB8 | FIXED | External CAN transceiver required |
| CAN transmit | CAN1_TX | PB9 | FIXED | External CAN transceiver required |
| RS-485 transmit | USART3_TX | PC10 | ALLOCATED | External RS-485 transceiver required |
| RS-485 receive | USART3_RX | PC11 | ALLOCATED | External RS-485 transceiver required |
| RS-485 DE/RE | GPIO output | PC12 | ALLOCATED | Default receive/driver-disabled |
| SWD data | SWDIO | PA13 | RESERVED | Never repurpose |
| SWD clock | SWCLK | PA14 | RESERVED | Never repurpose |
| Trace output | SWO | PB3 | RESERVED | Diagnostic trace |

PA11 is consumed by TIM1_CH4, so native USB FS is intentionally unavailable.
The product diagnostic USB connection uses USART2 and an external bridge. PA12
remains spare but cannot form a complete USB FS pair by itself.

### External storage

| Function | Peripheral | Pin | Status | Notes |
|---|---|---:|---|---|
| Shared storage clock | SPI2_SCK | PB13 | CONFIGURED CURRENT / ALLOCATED FUTURE | FRAM and NOR share bus |
| Shared storage MISO | SPI2_MISO | PB14 | CONFIGURED CURRENT / ALLOCATED FUTURE | VDDUSB-powered I/O |
| Shared storage MOSI | SPI2_MOSI | PB15 | CONFIGURED CURRENT / ALLOCATED FUTURE | VDDUSB-powered I/O |
| FRAM chip select | GPIO output | PA4 | CONFIGURED CURRENT / ALLOCATED FUTURE | Active-low, inactive at startup |
| NOR chip select | GPIO output | PC4 | CONFIGURED CURRENT / ALLOCATED FUTURE | Active-low, inactive at startup |

The shared-SPI decision is approved at the pin-allocation level. Schematic
approval still requires:

- compatible SPI modes or safe per-device reconfiguration;
- independent chip selects with inactive-level bias;
- verified device voltage and maximum clock rates;
- write-protect/hold handling where present;
- proof that one device cannot be unintentionally selected during reset;
- bus-access arbitration between configuration, fault logging, and firmware
  staging.

Standard SPI NOR is selected instead of Quad-SPI for the baseline. This avoids
consuming the TIM8 PC8/PC9 PWM pins and reduces LQFP64 routing pressure.
The approved software/BOM baseline is the 3.3 V, 16 MiB
`W25Q128JVSIQ` in SOIC-8, with PC4 chip-select pull-up and the standard-SPI
WP/IO2 and HOLD-or-RESET/IO3 pins pulled High. Physical schematic and HIL
approval remain open; see `docs/decisions/spi-nor-selection.md`.

## Pin-by-Pin Allocation Summary

| Pin | Future-PCB assignment | Important alternate/conflict note |
|---:|---|---|
| PA0 | ADC1_IN0, 0–10 V | TIM2_CH1/TIM5_CH1 unavailable |
| PA1 | ADC1_IN1, 4–20 mA | TIM2_CH2/TIM5_CH2 unavailable |
| PA2 | USART2_TX | Fixed diagnostic console |
| PA3 | USART2_RX | Fixed diagnostic console |
| PA4 | FRAM_CS | SPI1_NSS alternative not used |
| PA5 | STATUS_LED | SPI1_SCK and TIM2_CH1 unavailable |
| PA6 | Reserved TIM8_BKIN | TIM1_BKIN/SPI1_MISO alternatives unavailable |
| PA7 | Spare | TIM14_CH1/SPI1_MOSI reserve |
| PA8 | TIM1_CH1 | Unavailable only on current damaged board |
| PA9 | TIM1_CH2 | USART1_TX unavailable |
| PA10 | TIM1_CH3 | USART1_RX unavailable |
| PA11 | TIM1_CH4 | Native USB FS DM unavailable; VDDUSB required |
| PA12 | Spare | Native USB FS DP/CAN1 alternative reserve only |
| PA13 | SWDIO | Reserved |
| PA14 | SWCLK | Reserved |
| PA15 | Spare | TIM2_CH1/SPI NSS reserve |
| PB0 | Spare | ADC/TIM complementary-output reserve |
| PB1 | Spare | ADC/TIM complementary-output reserve |
| PB2 | Boot-sensitive spare | Keep clear until boot review |
| PB3 | SWO | TIM2_CH2/SPI alternatives unavailable |
| PB4 | Low-side driver nFAULT | EXTI input; TIM3_CH1 unavailable |
| PB5 | Low-side driver nENBL; current-board OUTPUT_ENABLE | Different board-profile polarity; TIM3_CH2 unavailable |
| PB6 | Digital output 1 | TIM4_CH1 optional after driver review |
| PB7 | Digital output 2 | TIM4_CH2 optional after driver review |
| PB8 | CAN1_RX | TIM/I2C alternatives unavailable |
| PB9 | CAN1_TX | TIM/I2C/SPI alternatives unavailable |
| PB10 | Spare | TIM2_CH3/USART3_TX reserve |
| PB11 | Not bonded in LQFP64 | Do not include in the spare-pin pool |
| PB12 | Reserved TIM1_BKIN | Storage chip select moved to PA4 |
| PB13 | SPI2_SCK | Shared storage bus |
| PB14 | SPI2_MISO | VDDUSB required |
| PB15 | SPI2_MOSI | VDDUSB required |
| PC0 | Digital input 1/interlock | ADC reserve sacrificed |
| PC1 | Digital input 2 | ADC reserve sacrificed |
| PC2 | Digital input 3 | ADC reserve sacrificed |
| PC3 | Digital input 4 | ADC reserve sacrificed |
| PC4 | NOR_CS | GPIO only in baseline |
| PC5 | FAULT_LED | GPIO only in baseline |
| PC6 | TIM8_CH1 | PWM bank A |
| PC7 | TIM8_CH2 | PWM bank A; current GPIO moves to PB5 |
| PC8 | TIM8_CH3 | SDIO/QuadSPI alternatives unavailable |
| PC9 | TIM8_CH4 | SDIO/QuadSPI alternatives unavailable |
| PC10 | USART3_TX | SPI3/SDIO alternatives unavailable |
| PC11 | USART3_RX | SPI3/SDIO alternatives unavailable |
| PC12 | RS485_DE | SPI3/SDIO/UART5 alternatives unavailable |
| PC13 | Service button | Input-only use preferred |
| PC14 | LSE_IN reserve | RTC crystal option |
| PC15 | LSE_OUT reserve | RTC crystal option |
| PD2 | Spare | SDIO command alternative reserve |
| PH0 | HSE_IN reserve | External clock/crystal option |
| PH1 | HSE_OUT reserve | External crystal option |
| BOOT0 | Boot strap | Default-low bias and service access required |
| NRST | Hardware reset | Connector/test point required |

## Peripheral Resource Budget

| Peripheral class | Allocated | Remaining / note |
|---|---|---|
| Advanced timers | TIM8 bank A, TIM1 bank B | Both four-channel banks consumed |
| General timers | TIM2 1 MHz Modbus RTU time base | TIM3/4/5/9–14 remain available, subject to pin mux |
| ADC | ADC1 channels 0 and 1 | ADC2/ADC3 and other channels remain available |
| CAN | CAN1 | CAN2 remains silicon-available but pin-conflicted |
| UART/USART | USART2, USART3 | USART1, USART6, UART4, UART5 remain available subject to pins |
| SPI | SPI2 shared storage | SPI1/SPI3 alternatives remain, SPI4 package access must be checked |
| USB | None | Native USB FS intentionally sacrificed by PA11 PWM allocation |
| SWD/SWO | PA13/PA14/PB3 | Preserved |
| DMA | None required by PWM or initial Modbus profile | Available for later acquisition/waveform features |

## Power, Protection, and Startup Rules

1. PA13, PA14, PB3, NRST, BOOT0, and all supply pins remain reserved.
2. LQFP64 has no external VDDUSB pin; it is internally connected to VDD. PA11,
   PA12, PB14, and PB15 remain in that I/O domain and therefore require a valid
   VDD supply, but no separate VDDUSB schematic pin or capacitor is permitted.
3. No 24 V, 0–10 V, 4–20 mA, CANH/CANL, or RS-485 A/B signal connects
   directly to the MCU.
4. Analog inputs require scaling, filtering, clamping, and source-fault review.
5. Industrial digital inputs require protected front ends and defined inactive
   levels.
6. Digital and PWM outputs require external drivers or buffers that default
   off through reset and MCU high-impedance intervals.
7. CAN and RS-485 require transceivers and reviewed termination/protection.
8. Storage chip selects and write-protect signals require safe external bias.
9. PWM BREAK inputs remain disabled until their electrical source and polarity
   are reviewed.
10. The current damaged board shall not be flashed with firmware that can drive
    PA8 nonzero.
11. PB11, VCAP_2, VDDUSB, PDR_ON, and BYPASS_REG are not bonded in the selected
    LQFP64 package. The schematic symbol must not expose them as usable pins.

## Design Review Gates

### Current-board implementation gate

- User completes the CubeMX checklist.
- CubeMX reports no pin/peripheral conflict.
- Generated diff disables TIM1/PA8 and configures TIM8 PC6–PC9.
- `OUTPUT_ENABLE` moves to PB5 with initial Low.
- Application multi-channel integration passes clean build and host tests.
- Target starts in STANDBY with every CCR equal to zero.
- Nonzero PWM is tested only in a controlled no-load HIL setup.

### Custom-PCB approval gate

- Complete schematic matches this pin allocation.
- VDD/VDDUSB/VDDA/VSSA/VCAP/VBAT decoupling is reviewed.
- PWM buffers, protected I/O, analog front ends, CAN, RS-485, and storage are
  electrically reviewed.
- DRV8803 current, thermal, VCLAMP/TVS energy, common-fault capture, external
  reset-safe bias, branch protection, and field-return routing are reviewed.
- BREAK circuit and default-off behavior are defined and tested.
- Boot strap, SWD/SWO, NRST, and recovery access are preserved.
- STM32CubeMX custom-board configuration has no conflict.
- Flash/RAM and bootloader budgets are approved.
- PCB layout, footprints, DRC, power integrity, and protection are reviewed.

No custom PCB order is approved until every gate above is closed.

## Authoritative References

- [DS10693: STM32F446xC/E datasheet](https://www.st.com/resource/en/datasheet/stm32f446re.pdf)
- [RM0390: STM32F446xx reference manual](https://www.st.com/resource/en/reference_manual/dm00135183.pdf)
- [UM1724: STM32 Nucleo-64 boards user manual](https://www.st.com/resource/en/user_manual/um1724-stm32-nucleo64-boards-mb1136-stmicroelectronics.pdf)
