# STM32F446VET6 Custom-Board CubeMX Configuration

## Document Status

Status: FROZEN USER-OPERATED CUBEMX INPUT; GENERATION NOT YET REVIEWED

Target: ordered `STM32F446VET6`, LQFP100 controller PCB

Authority:

- [STM32F446xC/E datasheet DS10693](https://www.st.com/resource/en/datasheet/stm32f446ze.pdf)
- [STM32F446 reference manual RM0390](https://www.st.com/resource/en/reference_manual/dm00135183.pdf)
- frozen V3 schematic netlist reviewed in
  `docs/test-results/pcb-schematic-v3-review-2026-07-23.md`
- application contracts in `controller_hardware_profile.c`

## Purpose and Ownership Boundary

This document is the exact user-operated generation checklist for the ordered
PCB. It defines every LQFP100 package pin, every enabled peripheral parameter,
the interrupt policy, safe output levels, and the generated-file review gate.

Do not edit `gpio.c`, `adc.c`, `dma.c`, `tim.c`, `can.c`, `spi.c`, `usart.c`,
`iwdg.c`, `stm32f4xx_hal_msp.c`, `stm32f4xx_it.c`, or their generated headers
by hand. The user applies this configuration in STM32CubeMX. Codex reviews the
generated diff before any custom-board build or flash.

Create a separate CubeMX project at:

```text
firmware/Industrial_Controller/board/stm32f446ve_custom
```

Do not overwrite or convert the existing NUCLEO
`firmware/Industrial_Controller/Industrial_Controller.ioc`. It targets a
different package, retains NUCLEO oscillator assignments, and uses CAN internal
loopback.

Do not use CubeMX **Set all free pins as analog**. Three apparently free pins
are routed to CN11, two are reserved timer-break candidates, four are reserved
oscillator pins, and three are required debug pins. Apply the dispositions in
the full package table below.

## CubeMX Project Creation

1. Select **File -> New STM32 Project -> MCU/MPU Selector**.
2. Search for and select the exact part number `STM32F446VET6`.
3. Confirm that CubeMX shows package `LQFP100`, 512 KiB Flash, and 128 KiB
   SRAM before selecting **Start Project**.
4. Set the project name to `Industrial_Controller_Custom` and the project
   location to `firmware/Industrial_Controller/board/stm32f446ve_custom`.
5. Select STM32CubeF4 HAL `V1.28.3`, matching the repository. Do not migrate or
   upgrade the HAL as part of board generation.

## Pin-Configuration Legend

The table uses these exact terms:

- `GPIO_Input`: digital input, no EXTI unless explicitly stated;
- `GPIO_Output PP`: push-pull output;
- `GPIO_Analog`: analog mode with the digital input buffer disabled;
- `AFx PP`: alternate-function push-pull with the stated AF number;
- `Unassigned`: no GPIO or peripheral selection in CubeMX;
- `Hardware only`: package power, reset, boot, or regulator pin that CubeMX
  does not configure.

All GPIO and alternate-function pins use `No pull` unless a row explicitly
states otherwise. External schematic resistors establish the required safe
levels. Do not duplicate them with internal pulls.

## Complete LQFP100 Pin Disposition

This table covers every package pad. `NC` means the frozen V3 netlist has no
functional connection to the MCU pad. An NC GPIO is deliberately placed in
`GPIO_Analog`, `No pull` to prevent a floating digital input buffer.

| Pin | MCU pad | Frozen PCB net / role | CubeMX selection | User label | Pull | Speed / initial state / restriction |
|---:|---|---|---|---|---|---|
| 1 | PE2 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 2 | PE3 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 3 | PE4 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 4 | PE5 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 5 | PE6 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 6 | VBAT | `+3V3` through assembly link | Hardware only | n/a | n/a | Never configure as GPIO |
| 7 | PC13 | `SERVICE_INPUT`, active low | `GPIO_Input` | `SERVICE_INPUT` | No pull | External 10 kOhm pull-up and switch to ground; no EXTI |
| 8 | PC14-OSC32_IN | DNP LSE footprint reserve | `Unassigned` | none | n/a | RCC LSE disabled; never drive as output |
| 9 | PC15-OSC32_OUT | DNP LSE footprint reserve | `Unassigned` | none | n/a | RCC LSE disabled; never drive as output |
| 10 | VSS | DGND | Hardware only | n/a | n/a | Ground pin |
| 11 | VDD | `+3V3` | Hardware only | n/a | n/a | Local 100 nF decoupling |
| 12 | PH0-OSC_IN | DNP HSE footprint reserve | `Unassigned` | none | n/a | RCC HSE disabled; never drive as output |
| 13 | PH1-OSC_OUT | DNP HSE footprint reserve | `Unassigned` | none | n/a | RCC HSE disabled; never drive as output |
| 14 | NRST | hardware reset | Hardware only | n/a | n/a | Preserve reset switch and SWD access |
| 15 | PC0 | `DIGITAL_INPUT1/INTERLOCK` | `GPIO_Input` | `INTERLOCK_INPUT` | No pull | ISO1212 logic; active-low fail-safe interlock; no EXTI |
| 16 | PC1 | `DIGITAL_INPUT2` | `GPIO_Input` | `DIGITAL_INPUT_2` | No pull | ISO1212 logic; active high; no EXTI |
| 17 | PC2 | `DIGITAL_INPUT3` | `GPIO_Input` | `DIGITAL_INPUT_3` | No pull | ISO1212 logic; active high; no EXTI |
| 18 | PC3 | `DIGITAL_INPUT4` | `GPIO_Input` | `DIGITAL_INPUT_4` | No pull | ISO1212 logic; active high; no EXTI |
| 19 | VDD | `+3V3` | Hardware only | n/a | n/a | Local 100 nF decoupling |
| 20 | VSSA | AGND | Hardware only | n/a | n/a | Analog ground only |
| 21 | VREF+ | filtered analog reference | Hardware only | n/a | n/a | `+3V3_A`, 100 nF plus 1 uF local bypass |
| 22 | VDDA | filtered analog supply | Hardware only | n/a | n/a | `+3V3_A`, 100 nF plus 1 uF local bypass |
| 23 | PA0 | `ADC1_IN0`, 0-10 V channel | `ADC1_IN0` | none | No pull | Analog mode; rank 1 |
| 24 | PA1 | `ADC1_IN1`, 4-20 mA channel | `ADC1_IN1` | none | No pull | Analog mode; rank 2 |
| 25 | PA2 | `UART2_TX` to CP2102N | `USART2_TX`, `AF7 PP` | none | No pull | Very High GPIO speed |
| 26 | PA3 | `UART2_RX` from CP2102N | `USART2_RX`, `AF7 PP` | none | No pull | Very High GPIO speed |
| 27 | VSS | DGND | Hardware only | n/a | n/a | Ground pin |
| 28 | VDD | `+3V3` | Hardware only | n/a | n/a | Local 100 nF decoupling |
| 29 | PA4 | `F-RAM_CS` | `GPIO_Output PP` | `FRAM_CS` | No pull | Low speed; initial **High** |
| 30 | PA5 | status LED | `GPIO_Output PP` | `STATUS_LED` | No pull | Low speed; initial **Low** |
| 31 | PA6 | NC; TIM8 break reserve | `GPIO_Analog` | none | No pull | Do not select TIM8_BKIN in this PCB revision |
| 32 | PA7 | CN11 pin 1 raw spare | `GPIO_Analog` | none | No pull | High impedance while unused; 3.3 V-only, never connect 24 V |
| 33 | PC4 | `NOR_CS` | `GPIO_Output PP` | `NOR_CS` | No pull | Low speed; initial **High** |
| 34 | PC5 | fault LED | `GPIO_Output PP` | `FAULT_LED` | No pull | Low speed; initial **Low** |
| 35 | PB0 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 36 | PB1 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 37 | PB2/BOOT1 | NC; boot-sensitive | `Unassigned` | none | n/a | Do not drive during startup |
| 38 | PE7 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 39 | PE8 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 40 | PE9 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 41 | PE10 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 42 | PE11 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 43 | PE12 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 44 | PE13 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 45 | PE14 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 46 | PE15 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 47 | PB10 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 48 | VCAP1 | regulator capacitor | Hardware only | n/a | n/a | 2.2 uF to DGND only; no other connection |
| 49 | VSS | DGND | Hardware only | n/a | n/a | Ground pin |
| 50 | VDD | `+3V3` | Hardware only | n/a | n/a | Local 100 nF decoupling |
| 51 | PB12 | NC; TIM1 break reserve | `GPIO_Analog` | none | No pull | Do not select TIM1_BKIN in this PCB revision |
| 52 | PB13 | `SPI2_SCK` | `SPI2_SCK`, `AF5 PP` | none | No pull | Very High GPIO speed |
| 53 | PB14 | `SPI2_MISO` | `SPI2_MISO`, `AF5 PP` | none | No pull | Very High GPIO speed |
| 54 | PB15 | `SPI2_MOSI` | `SPI2_MOSI`, `AF5 PP` | none | No pull | Very High GPIO speed |
| 55 | PD8 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 56 | PD9 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 57 | PD10 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 58 | PD11 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 59 | PD12 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 60 | PD13 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 61 | PD14 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 62 | PD15 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 63 | PC6 | `TIM8_PWM1` | `TIM8_CH1`, `AF3 PP` | none | No pull | Low speed; CCR1 initial 0 |
| 64 | PC7 | `TIM8_PWM2` | `TIM8_CH2`, `AF3 PP` | none | No pull | Low speed; CCR2 initial 0 |
| 65 | PC8 | `TIM8_PWM3` | `TIM8_CH3`, `AF3 PP` | none | No pull | Low speed; CCR3 initial 0 |
| 66 | PC9 | `TIM8_PWM4` | `TIM8_CH4`, `AF3 PP` | none | No pull | Low speed; CCR4 initial 0 |
| 67 | PA8 | `TIM1_PWM1` | `TIM1_CH1`, `AF1 PP` | none | No pull | Low speed; CCR1 initial 0 |
| 68 | PA9 | `TIM1_PWM2` | `TIM1_CH2`, `AF1 PP` | none | No pull | Low speed; CCR2 initial 0 |
| 69 | PA10 | `TIM1_PWM3` | `TIM1_CH3`, `AF1 PP` | none | No pull | Low speed; CCR3 initial 0 |
| 70 | PA11 | `TIM1_PWM4` | `TIM1_CH4`, `AF1 PP` | none | No pull | Low speed; CCR4 initial 0; native USB unavailable |
| 71 | PA12 | CN11 pin 2 raw spare | `GPIO_Analog` | none | No pull | High impedance while unused; 3.3 V-only, never connect 24 V |
| 72 | PA13 | `SWDIO` | SYS `Serial Wire`, `AF0` | none | System debug | Do not configure as GPIO |
| 73 | VCAP2 | regulator capacitor | Hardware only | n/a | n/a | 2.2 uF to DGND only; no other connection |
| 74 | VSS | DGND | Hardware only | n/a | n/a | Ground pin |
| 75 | VDD | `+3V3` | Hardware only | n/a | n/a | Local 100 nF decoupling |
| 76 | PA14 | `SWCLK` | SYS `Serial Wire`, `AF0` | none | System debug | Do not configure as GPIO |
| 77 | PA15 | CN11 pin 3 raw spare | `GPIO_Analog` | none | No pull | High impedance while unused; 3.3 V-only, never connect 24 V |
| 78 | PC10 | `RS-485_TX` | `USART3_TX`, `AF7 PP` | none | No pull | Very High GPIO speed |
| 79 | PC11 | `RS-485_RX` | `USART3_RX`, `AF7 PP` | none | No pull | Very High GPIO speed |
| 80 | PC12 | `RS-485_DE/NRE` | `GPIO_Output PP` | `RS485_DE_RE` | No pull | Low speed; initial **Low** selects receive |
| 81 | PD0 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 82 | PD1 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 83 | PD2 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 84 | PD3 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 85 | PD4 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 86 | PD5 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 87 | PD6 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 88 | PD7 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 89 | PB3 | `SWO` | SYS `Trace Asynchronous SW`, `AF0` | none | System debug | Do not configure as GPIO |
| 90 | PB4 | `OUTPUT_DRIVER_NFAULT`, active low | `GPIO_Input` | `OUTPUT_DRIVER_NFAULT` | No pull | External 10 kOhm pull-up; polled, no EXTI |
| 91 | PB5 | `OUTPUT_DRIVER_ENABLE`, active-low nENBL | `GPIO_Output PP` | `OUTPUT_DRIVER_NENBL` | No pull | Low speed; initial **High** disables DRV8803 |
| 92 | PB6 | `LOW_SIDE_OUTPUT1` | `GPIO_Output PP` | `LOW_SIDE_OUTPUT_1` | No pull | Low speed; initial **Low** |
| 93 | PB7 | `LOW_SIDE_OUTPUT2` | `GPIO_Output PP` | `LOW_SIDE_OUTPUT_2` | No pull | Low speed; initial **Low** |
| 94 | BOOT0 | boot strap and service jumper | Hardware only | n/a | External 100 kOhm pull-down | Normal boot is Low; separate from PC13 service input |
| 95 | PB8 | `CAN1_RX` | `CAN1_RX`, `AF9 PP` | none | No pull | Very High GPIO speed |
| 96 | PB9 | `CAN1_TX` | `CAN1_TX`, `AF9 PP` | none | No pull | Very High GPIO speed |
| 97 | PE0 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 98 | PE1 | NC | `GPIO_Analog` | none | No pull | Do not use |
| 99 | VSS | DGND | Hardware only | n/a | n/a | Ground pin |
| 100 | VDD | `+3V3` | Hardware only | n/a | n/a | Local 100 nF decoupling |

The CN11 spares are raw MCU pins, not protected PLC digital inputs. Their
current analog/high-impedance configuration is intentional. Using them later
requires a new software requirement, an electrical-level review, CubeMX
regeneration, and a firmware adapter; never apply 5 V or 24 V directly.

## Required GPIO Labels and Safe Levels

CubeMX creates the application GPIO macros from these exact, case-sensitive
user labels. Do not abbreviate them or retain the NUCLEO labels.

| Exact user label | Pin | Mode | Initial output level |
|---|---|---|---|
| `INTERLOCK_INPUT` | PC0 | input, no pull | n/a |
| `DIGITAL_INPUT_2` | PC1 | input, no pull | n/a |
| `DIGITAL_INPUT_3` | PC2 | input, no pull | n/a |
| `DIGITAL_INPUT_4` | PC3 | input, no pull | n/a |
| `SERVICE_INPUT` | PC13 | input, no pull | n/a |
| `OUTPUT_DRIVER_NFAULT` | PB4 | input, no pull | n/a |
| `OUTPUT_DRIVER_NENBL` | PB5 | push-pull output, low speed | **High** |
| `LOW_SIDE_OUTPUT_1` | PB6 | push-pull output, low speed | **Low** |
| `LOW_SIDE_OUTPUT_2` | PB7 | push-pull output, low speed | **Low** |
| `STATUS_LED` | PA5 | push-pull output, low speed | **Low** |
| `FAULT_LED` | PC5 | push-pull output, low speed | **Low** |
| `FRAM_CS` | PA4 | push-pull output, low speed | **High** |
| `NOR_CS` | PC4 | push-pull output, low speed | **High** |
| `RS485_DE_RE` | PC12 | push-pull output, low speed | **Low** |

CubeMX must emit the initial `HAL_GPIO_WritePin()` calls before each
corresponding `HAL_GPIO_Init()` call. This order keeps both memories
deselected, the DRV8803 disabled, both low-side commands inactive, the RS-485
transceiver in receive mode, and both LEDs off while the pins change from reset
state to output mode.

Do not enable EXTI for PC0-PC3, PC13, or PB4. The frozen application samples
all of them in the bounded cooperative main loop.

## RCC, SYS, and Clock Configuration

### Pinout & Configuration -> System Core -> RCC

| Parameter | Exact setting |
|---|---|
| HSE | Disable |
| LSE | Disable |

Do not select crystal, ceramic resonator, or bypass. The ordered HSE/LSE
footprints are DNP.

### Pinout & Configuration -> System Core -> SYS

| Parameter | Exact setting |
|---|---|
| Debug | `Trace Asynchronous SW` |
| Timebase Source | `SysTick` |

This reserves PA13/SWDIO, PA14/SWCLK, and PB3/SWO. Do not select JTAG because
PA15 is routed to CN11.

### Clock Configuration

| Parameter | Exact setting | Result |
|---|---:|---:|
| HSI | On, 16 MHz | PLL input source |
| LSI | On, nominal 32 kHz | IWDG source |
| PLL source | HSI | n/a |
| PLLM | 16 | 1 MHz PLL input |
| PLLN | 336 | 336 MHz VCO |
| PLLP | 4 | 84 MHz PLL system clock |
| PLLQ | 2 | Matches shared compiled `SystemClock_Config`; USB/RNG/SDIO are disabled |
| PLLR | 2 | Matches shared compiled `SystemClock_Config` |
| SYSCLK source | PLLCLK | 84 MHz |
| AHB prescaler | 1 | HCLK 84 MHz |
| APB1 prescaler | 2 | PCLK1 42 MHz; APB1 timers 84 MHz |
| APB2 prescaler | 1 | PCLK2 and APB2 timers 84 MHz |
| Voltage regulator scale | Scale 3 | Matches compiled clock function |
| Flash latency | 2 wait states | Matches compiled clock function |

The custom generated `main.c` is retained for CubeMX ownership but is not
compiled. The shared application `Core/Src/main.c` owns the compiled
`SystemClock_Config()`, so the custom `.ioc` must mirror the values above. Do
not enable USB, RNG, SDIO, Ethernet, RTC, MCO, I2S, SAI, or an external clock.

## ADC1 Configuration

### ADC1 -> Parameter Settings

| Parameter | Exact setting |
|---|---|
| Clock Prescaler | `PCLK2 divided by 4` (21 MHz ADC clock) |
| Resolution | 12 bits |
| Scan Conversion Mode | Enable |
| Continuous Conversion Mode | Disable |
| Discontinuous Conversion Mode | Disable |
| Number Of Conversion | 2 |
| End Of Conversion Selection | End of sequence |
| Data Alignment | Right |
| External Trigger Conversion Source | Regular conversion launched by software |
| External Trigger Conversion Edge | None |
| DMA Continuous Requests | Disable |

### ADC1 -> Regular Conversion

| Rank | Channel | Pin | Sampling time |
|---:|---|---|---|
| 1 | `ADC_CHANNEL_0` | PA0 | 84 cycles |
| 2 | `ADC_CHANNEL_1` | PA1 | 84 cycles |

Do not reverse the ranks. The DMA buffer is interpreted as `[0-10 V,
4-20 mA]` in that order.

### ADC1 -> DMA Settings

Add `ADC1` on `DMA2 Stream0 Channel0` with:

| DMA parameter | Exact setting |
|---|---|
| Direction | Peripheral to Memory |
| Peripheral Increment Address | Disable |
| Memory Increment Address | Enable |
| Peripheral Data Width | Half Word |
| Memory Data Width | Half Word |
| Mode | Normal |
| Priority | Low |
| FIFO Mode | Disable |
| Peripheral Burst | Single |
| Memory Burst | Single |

CubeMX must generate `dma.c`, `dma.h`, `hdma_adc1`, `MX_DMA_Init()`, the DMA2
clock enable, `__HAL_LINKDMA(adcHandle, DMA_Handle, hdma_adc1)`, and
`DMA2_Stream0_IRQHandler()` calling `HAL_DMA_IRQHandler(&hdma_adc1)`.

The application starts one two-sample normal-mode DMA transfer every 10 ms.
Do not select Circular mode and do not enable continuous ADC conversion.

## TIM8 and TIM1 PWM Configuration

Enable these channels only:

| Timer | Channel | Pin | AF | Logical PWM |
|---|---:|---|---:|---:|
| TIM8 | CH1 | PC6 | AF3 | 0 |
| TIM8 | CH2 | PC7 | AF3 | 1 |
| TIM8 | CH3 | PC8 | AF3 | 2 |
| TIM8 | CH4 | PC9 | AF3 | 3 |
| TIM1 | CH1 | PA8 | AF1 | 4 |
| TIM1 | CH2 | PA9 | AF1 | 5 |
| TIM1 | CH3 | PA10 | AF1 | 6 |
| TIM1 | CH4 | PA11 | AF1 | 7 |

### Parameter Settings for Both Timers

| Parameter | Exact setting |
|---|---|
| Clock Source | Internal Clock |
| Prescaler | 0 |
| Counter Mode | Up |
| Counter Period | 4199 |
| Clock Division | Division 1 |
| Repetition Counter | 0 |
| Auto-Reload Preload | Enable |
| Master Output Trigger | Reset |
| Master/Slave Mode | Disable |

For CH1 through CH4 on each timer:

| Channel parameter | Exact setting |
|---|---|
| Mode | PWM mode 1 |
| Pulse | 0 |
| Output Compare Preload | Enable |
| Fast Mode | Disable |
| CH Polarity | High |
| CH Idle State | Reset |

For the break/dead-time page on both advanced timers:

| Parameter | Exact setting |
|---|---|
| Break State | Disable |
| Off-State Selection for Run | Disable |
| Off-State Selection for Idle | Disable |
| Lock Configuration | Off |
| Dead Time | 0 |
| Automatic Output | Disable |

Do not select PA6/TIM8_BKIN or PB12/TIM1_BKIN. Do not enable complementary
outputs, timer DMA, or timer interrupts. Configure all eight channel GPIOs as
alternate-function push-pull, no pull, Low speed.

The frequency is:

```text
84,000,000 / (0 + 1) / (4199 + 1) = 20,000 Hz
```

All eight CCR values must be zero before the application starts PWM. External
100 kOhm pull-downs hold the buffer inputs low before timer ownership begins.

## CAN1 Configuration

Select CAN1 RX on PB8 and CAN1 TX on PB9, both AF9.

### CAN1 -> Parameter Settings

| Parameter | Exact setting |
|---|---|
| Mode | Normal |
| Prescaler | 6 |
| Time Quanta in Bit Segment 1 | 11 TQ |
| Time Quanta in Bit Segment 2 | 2 TQ |
| Re-Synchronization Jump Width | 1 TQ |
| Time Triggered Communication Mode | Disable |
| Automatic Bus-Off Management | Enable |
| Automatic Wake-Up Mode | Disable |
| Automatic Retransmission | Enable |
| Receive FIFO Locked Mode | Disable |
| Transmit FIFO Priority | Disable |

With PCLK1 at 42 MHz:

```text
42,000,000 / (6 * (1 + 11 + 2)) = 500,000 bit/s
sample point = (1 + 11) / 14 = 85.7 percent
```

Configure PB8/PB9 as AF9 push-pull, no pull, Very High speed. CAN filter banks
are configured by `CanService`; do not add a second software filter owner.

Leave all CAN NVIC interrupts disabled. The frozen architecture polls FIFO0
only through `CanService_TryReceive()`, and `CanDispatcher` remains its sole
caller. `CanService` also polls ESR for warning, passive, and bus-off state.
Enabling a CAN RX callback would create a second receive path and violate FIFO
ownership.

## USART2 Diagnostic Console

Select **USART2 -> Asynchronous** on PA2/PA3 AF7.

| Parameter | Exact setting |
|---|---|
| Baud Rate | 115200 bit/s |
| Word Length | 8 bits |
| Parity | None |
| Stop Bits | 1 |
| Data Direction | Receive and Transmit |
| Hardware Flow Control | None |
| Oversampling | 16 |

Use alternate-function push-pull, no pull, Very High speed. Do not enable the
USART2 interrupt or DMA. The console uses bounded blocking transmit and
zero-timeout polling receive in main context.

## USART3 RS-485 Port

Select **USART3 -> Asynchronous** on PC10/PC11 AF7. Do not select CubeMX
hardware RS-485 driver-enable mode because PC12 is the reviewed software-owned
combined DE/nRE signal.

| Parameter | Exact setting |
|---|---|
| Baud Rate | 38400 bit/s |
| Word Length | 9 bits in CubeMX (`8 data bits + parity`) |
| Parity | Even |
| Stop Bits | 1 |
| Data Direction | Receive and Transmit |
| Hardware Flow Control | None |
| Oversampling | 16 |

Use alternate-function push-pull, no pull, Very High speed on PC10/PC11. Keep
PC12 as `RS485_DE_RE`, push-pull, no pull, Low speed, initial Low. Enable only
the USART3 global interrupt; do not add USART3 DMA.

## TIM2 Modbus Timestamp

Select TIM2 internal clock and configure:

| Parameter | Exact setting |
|---|---|
| Prescaler | 83 |
| Counter Mode | Up |
| Counter Period | `0xFFFFFFFF` / 4294967295 |
| Clock Division | Division 1 |
| Auto-Reload Preload | Disable |
| Master Output Trigger | Reset |
| Master/Slave Mode | Disable |

The 84 MHz APB1 timer clock divided by 84 produces the 1 MHz, one-microsecond
free-running timestamp used for Modbus RTU framing. Do not enable a TIM2
channel, DMA request, or interrupt.

## SPI2 Shared Storage Bus

Select **SPI2 -> Full-Duplex Master** on PB13/PB14/PB15 AF5.

| Parameter | Exact setting |
|---|---|
| Mode | Master |
| Direction | 2 Lines |
| Data Size | 8 bits |
| Clock Polarity | Low |
| Clock Phase | 1 Edge |
| Hardware NSS | Disable / Software NSS |
| Baud Rate Prescaler | 8 |
| First Bit | MSB First |
| TI Mode | Disable |
| CRC Calculation | Disable |

Use alternate-function push-pull, no pull, Very High speed. At PCLK1 42 MHz,
the SCK rate is 5.25 MHz. Do not enable SPI interrupts or DMA. `FRAM_CS` on PA4
and `NOR_CS` on PC4 are independent software chip selects and both initialize
High.

## IWDG Configuration

Enable IWDG with:

| Parameter | Exact setting |
|---|---|
| Clock source | LSI |
| Prescaler | 16 |
| Reload | 4095 |

The nominal timeout is approximately 2.048 seconds at a nominal 32 kHz LSI;
actual tolerance follows the MCU LSI specification. CubeMX must generate
`MX_IWDG_Init()` in `iwdg.c`, but the shared application `main.c` must not call
it during peripheral startup. `WatchdogManager` starts the hardware only after
required module initialization completes.

## DMA and NVIC Policy

In **System Core -> NVIC**, select priority grouping
`4 bits for pre-emption priority, 0 bits for subpriority`
(`NVIC_PRIORITYGROUP_4`). Use these exact settings:

| Interrupt | Enabled | Pre-emption priority | Subpriority | Owner / reason |
|---|---:|---:|---:|---|
| SysTick | Yes | 15 | 0 | 1 ms HAL/application timebase |
| USART3 global | Yes | 3 | 0 | one-byte RS-485 RX/TX state machine |
| DMA2 Stream0 global | Yes | 5 | 0 | ADC two-halfword completion/error |
| ADC global | Yes | 5 | 0 | ADC overrun handling used by `HAL_ADC_Start_DMA()` |
| CAN1 RX0/RX1/TX/SCE | No | n/a | n/a | CAN receive/error state is polled |
| USART2 global | No | n/a | n/a | console is main-context polling/blocking |
| TIM1/TIM2/TIM8 | No | n/a | n/a | no timer ISR used |
| SPI2 global | No | n/a | n/a | storage bus is main-context polling |
| EXTI lines | No | n/a | n/a | all application GPIO inputs are polled |

Do not print, filter analog data, process Modbus frames, consume CAN frames, or
execute control policy in an ISR. Generated handlers shall only call the HAL
handler; existing callbacks perform bounded handoff.

## Project Manager and Code Generation

### Project Manager -> Project

| Parameter | Exact setting |
|---|---|
| Project Name | `Industrial_Controller_Custom` |
| Toolchain / IDE | CMake |
| Firmware Package | STM32Cube FW_F4 V1.28.3 |
| Application Structure | Basic |
| Minimum Heap Size | `0x200` |
| Minimum Stack Size | `0x400` |

### Project Manager -> Code Generator

- Enable **Keep User Code when re-generating**.
- Enable generation of peripheral initialization as separate `.c/.h` pairs.
- Generate a normal `Core/Inc` and `Core/Src` tree.
- Keep the duplicate generated `Drivers/` tree local; `.gitignore` excludes it
  and the build reuses the repository's reviewed HAL/CMSIS tree.
- Do not let CubeMX overwrite the application CMake files or linker scripts.
- Do not copy a NUCLEO board support package into the custom directory.

The generated custom `main.c` is retained for CubeMX review but is not compiled.
The application builds the shared repository `Core/Src/main.c` with custom
generated headers and peripheral sources. Do not manually move generated
initialization code into the shared `main.c`.

## Expected Generated Initialization Order

The compiled shared main performs this order:

```text
HAL_Init
SystemClock_Config
MX_GPIO_Init
MX_DMA_Init
MX_USART2_UART_Init
MX_CAN1_Init
MX_ADC1_Init
MX_TIM8_Init
MX_TIM1_Init
MX_USART3_UART_Init
MX_TIM2_Init
MX_SPI2_Init
ControllerHardwareProfile_ValidateGeneratedConfiguration
application module initialization
WatchdogManager initialization/start
```

`MX_GPIO_Init()` comes first so all discrete outputs enter explicit safe
levels. `MX_DMA_Init()` precedes `MX_ADC1_Init()` so the DMA clock/NVIC path is
ready before the ADC handle links to DMA. IWDG intentionally does not appear in
the early `MX_*` list.

## Generated-File Review Gate

After pressing **Generate Code**, do not flash. Stop and provide the entire
repository diff. Review must prove all of the following:

1. `main.h` contains every exact required GPIO label and no obsolete NUCLEO
   `SAFETY_INPUT`, `OUTPUT_ENABLE`, or `LD2` dependency in the custom tree.
2. `gpio.c` writes PA4/PC4/PB5 High and PA5/PC5/PB6/PB7/PC12 Low before GPIO
   output initialization.
3. `gpio.c` sets only confirmed NC and currently unused CN11 pins to analog;
   it does not configure PA13, PA14, PB3, NRST, BOOT0, PC14, PC15, PH0, or PH1
   as ordinary GPIO.
4. `adc.c` contains PA0 rank 1 and PA1 rank 2, two conversions, scan enabled,
   end-of-sequence EOC, software trigger, and 84-cycle sampling.
5. `dma.c` contains DMA2 Stream0 Channel0, halfword/halfword, memory increment,
   Normal mode, and the exact NVIC priority.
6. ADC MSP code links `hadc1.DMA_Handle` to `hdma_adc1`; generated IRQ code
   calls both `HAL_DMA_IRQHandler(&hdma_adc1)` and
   `HAL_ADC_IRQHandler(&hadc1)` from their respective handlers.
7. `tim.c` defines both `htim8` and `htim1`, eight PWM channels, PSC 0, ARR
   4199, CCR 0, break disabled, and exact PC6-PC9/PA8-PA11 AF mappings.
8. `can.c` uses NORMAL mode, the frozen 500 kbit/s timing, auto bus-off and
   retransmission enabled, and no CAN NVIC enable.
9. `usart.c` uses USART2 115200 8N1 without IRQ and USART3 38400 8E1 with the
   USART3 IRQ only.
10. `spi.c`, `tim.c`, and `iwdg.c` contain the exact settings in this document.
11. `stm32f4xx_hal_msp.c` selects `NVIC_PRIORITYGROUP_4`; the generated HAL
    configuration uses SysTick priority 15.
12. No pin is duplicated and CubeMX reports no conflict or unresolved clock
    warning.
13. No USB, Ethernet, SDIO, RTC, HSE, LSE, MCO, or unintended interrupt was
    enabled.
14. The existing NUCLEO source tree and `.ioc` are unchanged.

Only after this review passes shall Codex run the custom direct, relocated, and
bootloader clean builds. Flashing remains blocked until the assembled-board
power, rail, reset, SWD, and safe-output bring-up checks pass.
