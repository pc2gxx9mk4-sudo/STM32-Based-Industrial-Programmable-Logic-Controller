# STM32F446VE LQFP100 Pin Allocation Audit

## Audit Status

Status: COMPLETE FOR THE FROZEN CUSTOM-BOARD FUNCTIONS

Date: 2026-07-18

Authority: [STM32F446xC/E datasheet DS10693](https://www.st.com/resource/en/datasheet/stm32f446ze.pdf), especially the LQFP100 pinout, pin-description table, alternate-function table and power-supply scheme.

This audit applies only to `STM32F446VET6` LQFP100. The current NUCLEO profile
continues to use STM32F446RET6 LQFP64 and its existing separate audit.

## Frozen Assigned Functions

| Function | Port | LQFP100 pin | Required mode/AF | Audit result |
|---|---:|---:|---|---|
| 0–10 V input | PA0 | 23 | ADC1_IN0 | PASS |
| 4–20 mA input | PA1 | 24 | ADC1_IN1 | PASS |
| Diagnostic TX | PA2 | 25 | USART2_TX AF7 | PASS |
| Diagnostic RX | PA3 | 26 | USART2_RX AF7 | PASS |
| F-RAM CS | PA4 | 29 | GPIO output | PASS |
| Status LED | PA5 | 30 | GPIO output | PASS |
| TIM8 break reserve | PA6 | 31 | TIM8_BKIN AF3 | PASS, not enabled |
| Spare | PA7 | 32 | GPIO/unassigned | PASS |
| PWM 4 | PA8 | 67 | TIM1_CH1 AF1 | PASS |
| PWM 5 | PA9 | 68 | TIM1_CH2 AF1 | PASS |
| PWM 6 | PA10 | 69 | TIM1_CH3 AF1 | PASS |
| PWM 7 | PA11 | 70 | TIM1_CH4 AF1 | PASS |
| Spare | PA12 | 71 | GPIO/unassigned | PASS |
| SWDIO | PA13 | 72 | AF0 debug | PASS, reserved |
| SWCLK | PA14 | 76 | AF0 debug | PASS, reserved |
| Spare | PA15 | 77 | GPIO/unassigned | PASS |
| TIM1 break reserve | PB12 | 51 | TIM1_BKIN AF1 | PASS, not enabled |
| SPI2 SCK | PB13 | 52 | SPI2_SCK AF5 | PASS |
| SPI2 MISO | PB14 | 53 | SPI2_MISO AF5 | PASS |
| SPI2 MOSI | PB15 | 54 | SPI2_MOSI AF5 | PASS |
| SWO | PB3 | 89 | AF0 debug | PASS, reserved |
| Output-driver nFAULT | PB4 | 90 | GPIO/EXTI input | PASS |
| Output-driver nENBL | PB5 | 91 | GPIO output | PASS |
| Low-side output 1 | PB6 | 92 | GPIO output | PASS |
| Low-side output 2 | PB7 | 93 | GPIO output | PASS |
| CAN1 RX | PB8 | 95 | CAN1_RX AF9 | PASS |
| CAN1 TX | PB9 | 96 | CAN1_TX AF9 | PASS |
| Digital input/interlock | PC0 | 15 | GPIO input | PASS |
| Digital input 2 | PC1 | 16 | GPIO input | PASS |
| Digital input 3 | PC2 | 17 | GPIO input | PASS |
| Digital input 4 | PC3 | 18 | GPIO input | PASS |
| NOR CS | PC4 | 33 | GPIO output | PASS |
| Fault LED | PC5 | 34 | GPIO output | PASS |
| PWM 0 | PC6 | 63 | TIM8_CH1 AF3 | PASS |
| PWM 1 | PC7 | 64 | TIM8_CH2 AF3 | PASS |
| PWM 2 | PC8 | 65 | TIM8_CH3 AF3 | PASS |
| PWM 3 | PC9 | 66 | TIM8_CH4 AF3 | PASS |
| RS-485 TX | PC10 | 78 | USART3_TX AF7 | PASS |
| RS-485 RX | PC11 | 79 | USART3_RX AF7 | PASS |
| RS-485 DE/nRE | PC12 | 80 | GPIO output | PASS |
| Service input | PC13 | 7 | GPIO input | PASS |
| Hardware reset | NRST | 14 | dedicated reset | PASS |
| Boot strap | BOOT0 | 94 | dedicated boot | PASS |

## Package Power Pin Audit

| LQFP100 pins | Net / connection | Result |
|---|---|---|
| 11, 19, 28, 50, 75, 100 | +3V3, one local 100 nF per pin cluster | PASS |
| 10, 27, 49, 74, 99 | DGND | PASS |
| 20 | VSSA/AGND | PASS |
| 21 | VREF+ / +3V3_A with 100 nF + 1 uF | PASS |
| 22 | VDDA / +3V3_A with 100 nF + 1 uF | PASS |
| 6 | VBAT / +3V3 assembly link | PASS |
| 48 | VCAP1 / 2.2 uF to DGND only | PASS |
| 73 | VCAP2 / 2.2 uF to DGND only | PASS |

VDDUSB is not bonded on LQFP100. The datasheet states that it is internally
connected to VDD on packages without the dedicated pin. PA11, PA12, PB14 and
PB15 therefore operate from the 3.3 V VDD domain. PDR_ON is also not bonded;
the internal reset supervisor remains enabled.

## Duplicate and Peripheral Conflict Check

- No assigned MCU pin appears in two simultaneously enabled functions.
- TIM1 and TIM8 provide two independent four-channel PWM banks.
- SPI2 does not overlap CAN1, USART2, USART3 or the selected timer channels.
- PA11 TIM1_CH4 intentionally prevents native USB FS; USART2 plus CP2102N is
  the diagnostic USB path.
- PB12 and PA6 are reservations only. Enabling BREAK requires a separate
  polarity/filter/lock review and CubeMX regeneration.
- Additional LQFP100 pins PE0–PE15 and PD0–PD15 not listed above remain
  unassigned. They shall not be connected to field connectors or silently
  enabled without reopening this audit.

## Full Package Pin-Number Cross-Check

The following package sequence is retained for schematic-symbol verification:

```text
1 PE2, 2 PE3, 3 PE4, 4 PE5, 5 PE6, 6 VBAT, 7 PC13, 8 PC14,
9 PC15, 10 VSS, 11 VDD, 12 PH0, 13 PH1, 14 NRST, 15 PC0,
16 PC1, 17 PC2, 18 PC3, 19 VDD, 20 VSSA, 21 VREF+, 22 VDDA,
23 PA0, 24 PA1, 25 PA2, 26 PA3, 27 VSS, 28 VDD, 29 PA4,
30 PA5, 31 PA6, 32 PA7, 33 PC4, 34 PC5, 35 PB0, 36 PB1,
37 PB2, 38 PE7, 39 PE8, 40 PE9, 41 PE10, 42 PE11, 43 PE12,
44 PE13, 45 PE14, 46 PE15, 47 PB10, 48 VCAP1, 49 VSS, 50 VDD,
51 PB12, 52 PB13, 53 PB14, 54 PB15, 55 PD8, 56 PD9, 57 PD10,
58 PD11, 59 PD12, 60 PD13, 61 PD14, 62 PD15, 63 PC6, 64 PC7,
65 PC8, 66 PC9, 67 PA8, 68 PA9, 69 PA10, 70 PA11, 71 PA12,
72 PA13, 73 VCAP2, 74 VSS, 75 VDD, 76 PA14, 77 PA15, 78 PC10,
79 PC11, 80 PC12, 81 PD0, 82 PD1, 83 PD2, 84 PD3, 85 PD4,
86 PD5, 87 PD6, 88 PD7, 89 PB3, 90 PB4, 91 PB5, 92 PB6,
93 PB7, 94 BOOT0, 95 PB8, 96 PB9, 97 PE0, 98 PE1, 99 VSS,
100 VDD
```

## CubeMX Gate

The user, not firmware source code, will create the VET6 custom-board profile
after schematic review. Required review points are:

1. Select exact `STM32F446VET6` LQFP100.
2. Apply only the frozen assignments above.
3. Initialize PA4 and PC4 High; PB5 High; PB6/PB7 Low; PC12 Low.
4. Configure TIM8 PC6–PC9 and TIM1 PA8–PA11 at 20 kHz with all compares zero.
5. Configure ADC1 IN0/IN1, CAN1 PB8/PB9 normal mode, USART2, USART3 and SPI2.
6. Preserve Serial Wire plus SWO, NRST and BOOT0 access.
7. Keep HSE/LSE disabled unless the clock design is formally reopened.
8. Generate code, then review the complete generated diff and run the full
   host/ARM regression before any custom-board flash.
