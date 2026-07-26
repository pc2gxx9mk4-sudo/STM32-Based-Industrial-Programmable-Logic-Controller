# STM32F446VET6 Custom-Board CubeMX Checklist

## Purpose

This is the exact user-operated generation checklist for the ordered PCB.
Do not edit `gpio.c`, `adc.c`, `dma.c`, `tim.c`, `can.c`, or their generated
headers by hand. Create a separate CubeMX project in
`firmware/Industrial_Controller/board/stm32f446ve_custom`; do not overwrite the
existing NUCLEO `Industrial_Controller.ioc` or `Core` directory.

## Device and Clock

1. Select exact MCU `STM32F446VET6`, package `LQFP100`.
2. Keep HSI as the PLL source and LSI for IWDG.
3. Keep HSE and LSE disabled; the ordered crystal footprints are DNP.
4. Preserve the existing reviewed clock tree: SYSCLK/HCLK 84 MHz, APB1
   42 MHz, APB2 84 MHz, APB1 timer clock 84 MHz, APB2 timer clock 84 MHz.
   With HSI 16 MHz this uses PLLM 16, PLLN 336 and PLLP 4.
5. Enable `Serial Wire` plus `Trace Asynchronous SW` so PA13, PA14, and PB3
   remain debug pins.

## GPIO Labels and Initial Levels

Use these exact user labels because the application compile gate checks them:

| Label | Pin | Mode | Pull | Initial level / note |
|---|---|---|---|---|
| `INTERLOCK_INPUT` | PC0 | input | no pull | external ISO1212 logic |
| `DIGITAL_INPUT_2` | PC1 | input | no pull | external ISO1212 logic |
| `DIGITAL_INPUT_3` | PC2 | input | no pull | external ISO1212 logic |
| `DIGITAL_INPUT_4` | PC3 | input | no pull | external ISO1212 logic |
| `SERVICE_INPUT` | PC13 | input | no pull | external pull-up; button active low |
| `OUTPUT_DRIVER_NFAULT` | PB4 | input | no pull | external pull-up; active low |
| `OUTPUT_DRIVER_NENBL` | PB5 | push-pull output | no pull | **HIGH before GPIO init** |
| `LOW_SIDE_OUTPUT_1` | PB6 | push-pull output | no pull | **LOW before GPIO init** |
| `LOW_SIDE_OUTPUT_2` | PB7 | push-pull output | no pull | **LOW before GPIO init** |
| `STATUS_LED` | PA5 | push-pull output | no pull | LOW |
| `FAULT_LED` | PC5 | push-pull output | no pull | LOW |
| `FRAM_CS` | PA4 | push-pull output | no pull | HIGH |
| `NOR_CS` | PC4 | push-pull output | no pull | HIGH |
| `RS485_DE_RE` | PC12 | push-pull output | no pull | LOW |

Use low GPIO speed for ordinary outputs. Do not enable PB4 EXTI yet; polling in
the bounded main-loop adapter is the frozen first-board policy. PA6 and PB12
remain unconfigured reservations, not timer-break inputs.

## ADC1 and DMA

1. Enable ADC1 IN0 on PA0 and ADC1 IN1 on PA1.
2. Resolution 12 bit; data alignment right.
3. Scan conversion enabled; continuous conversion disabled.
4. Software trigger; two regular conversions.
5. Rank 1 `ADC_CHANNEL_0`, rank 2 `ADC_CHANNEL_1`.
6. Sampling time 84 cycles for both ranks.
7. DMA continuous requests disabled; EOC selection end of sequence.
8. Add ADC1 DMA request on DMA2 Stream0 Channel0:
   peripheral-to-memory, peripheral increment disabled, memory increment
   enabled, peripheral and memory data width halfword, circular disabled,
   normal mode, low priority, FIFO disabled.
9. Enable DMA2 Stream0 interrupt. Use a lower urgency than safety-critical
   control; priority 5/subpriority 0 is the application baseline.
10. CubeMX must generate `MX_DMA_Init()` and link `hadc1.DMA_Handle`.

## PWM Timers

Configure TIM8 CH1-CH4 on PC6-PC9 and TIM1 CH1-CH4 on PA8-PA11:

- PWM generation CHx, PWM mode 1, active high;
- prescaler 0;
- up counter;
- period 4199 when the timer clock is 84 MHz, producing 20 kHz;
- pulse/CCR 0 for every channel;
- auto-reload preload enabled;
- fast mode disabled;
- break disabled, automatic output disabled, dead time 0.

For the frozen 84 MHz APB2 timer clock,
`84000000 / (4199 + 1) = 20000 Hz`. TIM1 and TIM8 must have the same period.

## CAN1

Enable CAN1 on PB8/PB9 AF9:

- normal mode;
- prescaler 6, SJW 1 TQ, BS1 11 TQ, BS2 2 TQ;
- time-triggered mode disabled;
- auto bus-off enabled;
- auto wake-up disabled;
- auto retransmission enabled;
- receive FIFO locked disabled;
- transmit FIFO priority disabled;
- RX0 interrupt enabled with the existing project priority policy.

At PCLK1 42 MHz this is `42 MHz / (6 * (1 + 11 + 2)) = 500 kbit/s`.

## Existing Peripherals to Preserve

- USART2 PA2/PA3: 115200, 8N1 diagnostic console.
- USART3 PC10/PC11: 38400, 8E1; PC12 remains software DE/nRE.
- TIM2: 1 MHz free-running timing source for Modbus frame timing.
- SPI2 PB13/PB14/PB15: master, full duplex, mode 0, software NSS, prescaler 8
  for 5.25 MHz at PCLK1 42 MHz.
- IWDG: LSI, existing watchdog configuration; application starts it through
  `WatchdogManager`, not through automatic startup code.
- USART, CAN, ADC/DMA and required IRQ handlers must remain generated.

## Code Generation

1. Set the CubeMX project location to
   `firmware/Industrial_Controller/board/stm32f446ve_custom` and keep its `.ioc`
   there. Generate a normal `Core/Inc` and `Core/Src` tree.
2. Preserve separate `.c/.h` files per peripheral.
3. The custom generated `main.c` is retained for CubeMX ownership/review but is
   not compiled; the application uses the repository's shared
   `Core/Src/main.c` with the custom generated headers and peripheral sources.
4. Generate with the same STM32CubeF4 HAL version already in the repository;
   do not upgrade the HAL during this migration.
5. Do not let CubeMX overwrite application CMake sources or remove custom
   linker settings.
6. Do not commit the duplicate generated `Drivers/` tree; CMake deliberately
   reuses the existing reviewed HAL/CMSIS tree and `.gitignore` excludes the
   duplicate directory.
7. After generation, stop and provide the complete repository diff for review
   before building or flashing.

## Post-Generation Gate

The review must prove:

- exact VET6/LQFP100 device identity;
- all labels/pins/initial levels above;
- two ADC ranks and correctly linked normal-mode DMA;
- eight PWM channels at exactly 20 kHz with zero CCR;
- CAN normal mode and recovery policy;
- no pin duplication, unexpected oscillator, USB, Ethernet, or new interrupt;
- bootloader and application both retain safe reset behavior;
- NUCLEO development profile remains buildable from its preserved source.
