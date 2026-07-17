# STM32F446RE LQFP64 Pin Allocation Audit

## Audit Status

Status: COMPLETE FOR CURRENT FROZEN FUNCTIONS

Date: 2026-07-17

Authority: [STM32F446xC/E datasheet DS10693 Rev 11](https://www.st.com/resource/en/datasheet/stm32f446mc.pdf), especially Figure 10, Table 10, Table 11, and the power-supply notes.

This audit checks STM32F446RET6 in LQFP64. It does not infer availability from
larger STM32F446 packages.

## Package-Specific Corrections

1. PB11 is not bonded in LQFP64 and is removed from the spare-pin pool.
2. VCAP_2 is not bonded in LQFP64. The regulator uses the datasheet-specified
   single-VCAP external capacitor arrangement.
3. VDDUSB is not bonded in LQFP64 and is internally connected to VDD. No
   separate VDDUSB symbol pin or decoupling network shall be invented.
4. PA11, PA12, PB14, and PB15 remain the GPIOs associated with the USB supply
   domain and therefore operate from the internally connected VDD level.
5. PDR_ON is not bonded in LQFP64; the internal reset supervisor remains enabled.
6. PB2 is also BOOT1 and remains boot-sensitive.

## Assigned Function Audit

| Function | Pin | Required mode/AF | Package/AF result | Conflicting alternatives intentionally unavailable | Result |
|---|---|---|---|---|---|
| 0–10 V input | PA0 | ADC1_IN0 | Bonded; ADC12_IN0 | TIM2_CH1, TIM5_CH1 | PASS |
| 4–20 mA input | PA1 | ADC1_IN1 | Bonded; ADC12_IN1 | TIM2_CH2, TIM5_CH2 | PASS |
| Diagnostic TX | PA2 | USART2_TX AF7 | Bonded; AF7 confirmed | TIM2_CH3, TIM5_CH3, TIM9_CH1 | PASS |
| Diagnostic RX | PA3 | USART2_RX AF7 | Bonded; AF7 confirmed | TIM2_CH4, TIM5_CH4, TIM9_CH2 | PASS |
| FRAM CS | PA4 | GPIO output | Bonded | SPI1_NSS, SPI3_NSS | PASS |
| Status LED | PA5 | GPIO output | Bonded | SPI1_SCK, TIM2_CH1 | PASS |
| TIM8 break reserve | PA6 | TIM8_BKIN AF3 | Bonded; AF3 confirmed | TIM1_BKIN, SPI1_MISO | PASS |
| Spare | PA7 | GPIO/unassigned | Bonded | SPI1_MOSI, TIM14_CH1 reserve | PASS |
| PWM 4 | PA8 | TIM1_CH1 AF1 | Bonded; AF1 confirmed | MCO1, I2C3_SCL | PASS, future PCB only |
| PWM 5 | PA9 | TIM1_CH2 AF1 | Bonded; AF1 confirmed | USART1_TX, SPI2_SCK | PASS |
| PWM 6 | PA10 | TIM1_CH3 AF1 | Bonded; AF1 confirmed | USART1_RX | PASS |
| PWM 7 | PA11 | TIM1_CH4 AF1 | Bonded; AF1 confirmed | CAN1_RX, USB DM | PASS; VDD-domain note applies |
| Spare | PA12 | GPIO/unassigned | Bonded | CAN1_TX, USB DP | PASS; VDD-domain note applies |
| SWD data | PA13 | SWDIO AF0 | Bonded; debug reserved | GPIO/JTAG reuse prohibited | PASS |
| SWD clock | PA14 | SWCLK AF0 | Bonded; debug reserved | GPIO/JTAG reuse prohibited | PASS |
| Spare | PA15 | GPIO/unassigned | Bonded | SPI/JTAG/TIM alternatives reserve | PASS |
| Spare analog/timer | PB0 | GPIO/unassigned | Bonded | ADC12_IN8, complementary timers | PASS |
| Spare analog/timer | PB1 | GPIO/unassigned | Bonded | ADC12_IN9, complementary timers | PASS |
| Boot-sensitive spare | PB2 | BOOT1/GPIO | Bonded; BOOT1 confirmed | QUADSPI clock and SPI3 alternatives | PASS with boot constraint |
| SWO | PB3 | JTDO/SWO AF0 | Bonded; trace reserved | SPI1/SPI3 clocks | PASS |
| Low-side driver fault | PB4 | GPIO EXTI input | Bonded | NJTRST, TIM3_CH1, SPI MISO | PASS; future PCB only |
| Low-side driver disable / current output enable | PB5 | GPIO output | Bonded | TIM3_CH2, SPI MOSI, CAN2_RX | PASS; board-profile polarity differs |
| Digital output 1 | PB6 | GPIO output | Bonded | TIM4_CH1, CAN2_TX | PASS |
| Digital output 2 | PB7 | GPIO output | Bonded | TIM4_CH2, USART1_RX | PASS |
| CAN1 RX | PB8 | CAN1_RX AF9 | Bonded; AF9 confirmed | I2C1_SCL, TIM4_CH3, SDIO_D4 | PASS |
| CAN1 TX | PB9 | CAN1_TX AF9 | Bonded; AF9 confirmed | I2C1_SDA, SPI2_NSS, TIM4_CH4 | PASS |
| Spare | PB10 | GPIO/unassigned | Bonded | SPI2_SCK, USART3_TX | PASS |
| Unavailable | PB11 | None | Not bonded in LQFP64 | Replaced by package VCAP_1 resource | REMOVED |
| TIM1 break reserve | PB12 | TIM1_BKIN AF1 | Bonded; AF1 confirmed | SPI2_NSS, CAN2_RX | PASS |
| Storage SCK | PB13 | SPI2_SCK AF5 | Bonded; AF5 confirmed | CAN2_TX, TIM1_CH1N | PASS |
| Storage MISO | PB14 | SPI2_MISO AF5 | Bonded; AF5 confirmed | TIM1/TIM8 complementary outputs | PASS; VDD-domain note applies |
| Storage MOSI | PB15 | SPI2_MOSI AF5 | Bonded; AF5 confirmed | TIM1/TIM8 complementary outputs | PASS; VDD-domain note applies |
| Digital input 1/interlock | PC0 | GPIO input | Bonded | ADC alternatives intentionally unused | PASS |
| Digital input 2 | PC1 | GPIO input | Bonded | ADC/SPI alternatives intentionally unused | PASS |
| Digital input 3 | PC2 | GPIO input | Bonded | ADC/SPI alternatives intentionally unused | PASS |
| Digital input 4 | PC3 | GPIO input | Bonded | ADC/SPI alternatives intentionally unused | PASS |
| NOR CS | PC4 | GPIO output | Bonded | Alternate functions not required | PASS |
| Fault LED | PC5 | GPIO output | Bonded | USART3_RX alternative unused | PASS |
| PWM 0 | PC6 | TIM8_CH1 AF3 | Bonded; AF3 confirmed | TIM3_CH1, SDIO_D6 | PASS |
| PWM 1 | PC7 | TIM8_CH2 AF3 | Bonded; AF3 confirmed | SPI2_SCK, TIM3_CH2 | PASS |
| PWM 2 | PC8 | TIM8_CH3 AF3 | Bonded; AF3 confirmed | SDIO_D0, trace | PASS |
| PWM 3 | PC9 | TIM8_CH4 AF3 | Bonded; AF3 confirmed | QuadSPI, SDIO_D1 | PASS |
| RS-485 TX | PC10 | USART3_TX AF7 | Bonded; AF7 confirmed | SPI3_SCK, SDIO_D2 | PASS |
| RS-485 RX | PC11 | USART3_RX AF7 | Bonded; AF7 confirmed | SPI3_MISO, SDIO_D3 | PASS |
| RS-485 DE/RE | PC12 | GPIO output | Bonded | USART3_CK, SPI3_MOSI | PASS |
| Service button | PC13 | GPIO input | Bonded; low-drive-domain pin | No output use | PASS |
| LSE input reserve | PC14 | OSC32_IN | Bonded | GPIO unavailable if LSE fitted | PASS |
| LSE output reserve | PC15 | OSC32_OUT | Bonded | GPIO unavailable if LSE fitted | PASS |
| Spare | PD2 | GPIO/unassigned | Bonded | SDIO_CMD, UART5_RX | PASS |
| HSE input reserve | PH0 | OSC_IN | Bonded | GPIO unavailable if HSE fitted | PASS |
| HSE output reserve | PH1 | OSC_OUT | Bonded | GPIO unavailable if HSE fitted | PASS |
| Boot strap | BOOT0 | Boot input | Bonded; dedicated | Default-low bias required | PASS |
| Hardware reset | NRST | Reset | Bonded; dedicated | SWD/test access required | PASS |

## Duplicate Assignment Check

Every assigned function has one unique MCU pin. No assigned pin appears in two
simultaneously enabled functions. Reservations are exclusive and cannot be
enabled without reopening this audit.

## Peripheral Conflict Summary

- CAN1 PB8/PB9 does not overlap the two PWM banks, USART2, USART3, or SPI2.
- SPI2 PB13/PB14/PB15 prevents using the complementary timer outputs and CAN2
  alternatives on those pins.
- TIM1_CH4 on PA11 intentionally eliminates native USB FS because PA12 alone
  cannot provide a USB pair.
- TIM8 PC6–PC9 intentionally eliminates SDIO and the useful LQFP64 QuadSPI route
  on PC8/PC9.
- USART3 PC10/PC11 and GPIO PC12 intentionally eliminate the corresponding
  SPI3/SDIO alternatives.
- CAN2 is not allocated because its accessible alternatives conflict with the
  protected-output, storage, and break-reserve plan.

## PCB Symbol and Power Checklist

- Use the STM32F446RET6 LQFP64 symbol, not a generic STM32F446 superset symbol.
- Mark PB11, VCAP_2, VDDUSB, PDR_ON, and BYPASS_REG as not bonded for this package.
- Connect and decouple every bonded VDD/VSS pair.
- Connect VDDA/VSSA according to the analog power design.
- Use the single VCAP_1 capacitor specified for one-VCAP packages.
- Keep all PA11/PA12/PB14/PB15 signals within the internally VDD-powered domain.
- Preserve BOOT0, PB2/BOOT1, NRST, SWDIO, SWCLK, and SWO access.
