# Custom-Board Firmware Profile Requirements

## Document Status

Status: FROZEN FOR DIRECT HAL IMPLEMENTATION; HIL OPEN

Target hardware: ordered STM32F446VET6 LQFP100 controller PCB

Architecture: bare-metal cooperative main loop; no RTOS

## Problem Statement

The application architecture and protocol modules are implemented, but the
checked-in STM32CubeMX project still targets the NUCLEO-F446RE development
board. The ordered controller uses STM32F446VET6 and exposes additional input,
output, analog, PWM, service, indicator, and external-CAN hardware. A reviewed
profile boundary is required so the final application cannot silently build or
run with the development pin count, CAN loopback mode, or unavailable service
input.

## Scope

In scope:

- a compile-time development/custom hardware-profile selection;
- final-board adapters for four digital inputs, two protected low-side output
  commands, driver enable/fault, two ADC channels, eight PWM channels, service
  input, status/fault indicators, and normal-mode CAN;
- one reviewed, compile-time-selected HAL initialization tree for both the
  development and custom boards;
- direct custom-board GPIO, ADC/DMA, timer, CAN, UART, SPI, watchdog, clock,
  and interrupt settings without a second CubeMX project;
- fail-closed compile-time and startup validation of the selected static
  configuration;
- preservation of the NUCLEO profile and all existing host/ARM regression
  tests;
- factory runtime configuration and programming-plan support for the final
  STM32F446VET6 profile.

Out of scope:

- PCB net, footprint, BOM, protection, termination, or component changes;
- automatic regeneration of the shared initialization tree by CubeMX;
- a duplicate custom-board `Core`, `Drivers`, startup, or HAL source tree;
- extending CAN protocol 1.0 beyond PWM logical channel zero;
- adding a remote digital-output command protocol;
- automatic activation of either 24 V output merely because the state machine
  enters RUNNING;
- enabling reserved TIM1/TIM8 break inputs without a separate polarity and
  hardware review;
- production electrical, EMC, thermal, isolation, analog-accuracy, bus, or
  power-cut qualification.

## Functional Requirements

| ID | Requirement |
|---|---|
| CBF-FR-001 | CMake shall select exactly one profile: the existing NUCLEO development profile by default or `STM32F446VE_CUSTOM_PCB` when explicitly requested. |
| CBF-FR-002 | Profile-dependent channel counts and adapter behavior shall have one source of truth and shall not be duplicated as unrelated numeric constants. |
| CBF-FR-003 | The development profile shall retain one active-low PC13 safety input, one PB5 prototype output, one PA0 analog channel, four TIM8 PWM channels, unavailable maintenance input, and CAN internal loopback. |
| CBF-FR-004 | The custom profile shall expose PC0 as the active-low interlock and PC1-PC3 as active-high general digital inputs through the existing four-channel bank. |
| CBF-FR-005 | The custom profile shall expose PB6/PB7 as two active-high DRV8803 commands, PB5 as active-low global `nENBL`, and PB4 as active-low `nFAULT`. |
| CBF-FR-006 | Custom digital-output requests shall initialize false, remain false until explicitly requested, and be physically applied only while RUNNING with no active fault and no driver fault. |
| CBF-FR-007 | The output API shall support independent bounded requests for logical channels 0 and 1 without defining a new CAN or Modbus write layout. |
| CBF-FR-008 | The custom profile shall expose PA0/ADC1_IN0 as 0-10 V millivolts and PA1/ADC1_IN1 as 4-20 mA microamps through one two-rank ADC1 DMA sequence every 10 ms. |
| CBF-FR-009 | The custom default 0-10 V scale shall reflect the ordered 100 kOhm/33.2 kOhm divider; the 4-20 mA scale shall reflect the ordered 120 Ohm shunt. Both remain runtime-calibratable within reviewed limits. |
| CBF-FR-010 | Existing channel-zero snapshot, telemetry, protocol, and analog fault semantics shall remain compatible. Channel one shall be available through the bank/runtime diagnostic interfaces without an invented protocol layout. |
| CBF-FR-011 | Initial analog invalidity shall not become a universal RUN prerequisite. Existing confirmed channel-zero range and post-validity stale faults remain authoritative. |
| CBF-FR-012 | The custom profile shall expose logical PWM 0-3 on TIM8 PC6-PC9 and logical PWM 4-7 on TIM1 PA8-PA11, all at 20 kHz and zero compare at startup. |
| CBF-FR-013 | CAN protocol 1.0 `SET_PWM_DUTY` shall continue to address logical PWM channel zero only. UART maintenance commands may select any configured channel. |
| CBF-FR-014 | The custom service input on PC13 shall be available to maintenance authorization and interpreted asserted-low. It shall not be confused with BOOT0. |
| CBF-FR-015 | PA5 shall retain the state/status indication and PC5 shall illuminate whenever the controller is in FAULT. Both shall be non-blocking. |
| CBF-FR-016 | The final factory runtime profile shall be named `stm32f446ve-lqfp100-v1`, require two ordered analog records, and generate a programming plan that identifies `STM32F446VET6` and 512 KiB Flash. |
| CBF-FR-017 | The existing development factory profile shall remain parseable for historical development packages and regression tests. |
| CBF-FR-018 | Startup diagnostics shall print the selected English profile name and actual input, output, analog, and PWM channel counts. |
| CBF-FR-019 | The custom target shall build from the existing shared `Core` tree and shall not require a second CubeMX project or duplicated generated source directory. |
| CBF-FR-020 | Board-dependent HAL initialization shall be selected only by `INDUSTRIAL_CUSTOM_BOARD`; the default build shall retain the reviewed NUCLEO settings and the custom build shall apply the frozen VET6 pin/peripheral configuration. |
| CBF-FR-021 | The custom direct HAL configuration shall include all 100 LQFP100 pin dispositions, two-rank ADC1 DMA, eight PWM channels, CAN normal mode, USART2/USART3, TIM2, SPI2, IWDG, and the frozen NVIC policy. |

## Safety Requirements

| ID | Requirement |
|---|---|
| CBF-SR-001 | Static HAL initialization shall set PA4/PC4 high, PB5 high, PB6/PB7 low, PC12 low, and every PWM compare to zero before application modules initialize. |
| CBF-SR-002 | Output initialization, STOP, fault, maintenance authorization, control-lease release/timeout, and departure from RUNNING shall synchronously command PWM compares zero and the digital-output bank safe. |
| CBF-SR-003 | A custom output-driver fault sample or read failure shall disable the driver, command both inputs low, latch the output-control fault path, and prevent fault clear until the sample is valid and inactive. |
| CBF-SR-004 | No diagnostic shall automatically enter RUNNING, clear a real fault, assert a digital output, or request nonzero PWM on the custom board. |
| CBF-SR-005 | The interlock shall fail safe: low, unpowered/open field loop, invalid bank, or unavailable adapter shall prevent or terminate RUNNING through the existing safety fault path. |
| CBF-SR-006 | The custom application shall fail its build when required board symbols are absent and shall fail startup validation when frozen GPIO labels/pins, ADC/DMA shape, timer shape, CAN mode, CAN 500 kbit/s timing, or channel counts differ from the frozen profile. |
| CBF-SR-007 | The application shall never enable both the development automatic-output behavior and custom independent-output behavior in one build. |
| CBF-SR-008 | ADC/DMA interrupt work shall only publish a bounded two-sample record and counters. Filtering, scaling, faults, UART, and protocol processing remain in main context. |
| CBF-SR-009 | CAN internal-loopback diagnostics shall refuse to start when the custom normal-mode CAN profile is active. |
| CBF-SR-010 | Reserved timer break pins shall remain disabled; buffer input pull-downs and immediate CCR-zero software remain the current PWM safety mechanisms. |
| CBF-SR-011 | Direct GPIO initialization shall write every safety-relevant output data level before changing the associated pin to output mode. |
| CBF-SR-012 | Confirmed unconnected GPIOs shall use analog/no-pull mode; oscillator, debug, boot, reset, and boot-sensitive reservations shall not be repurposed as ordinary GPIO. |
| CBF-SR-013 | CAN NVIC receive interrupts shall remain disabled because `CanDispatcher` is the only production caller of the polled `CanService_TryReceive()` path. |

## Timing and Resource Requirements

- Main-loop work remains bounded by four inputs, two digital outputs, two
  analog channels, and eight PWM channels.
- ADC1 acquires one two-rank normal-mode DMA sequence every 10 ms.
- Both PWM timers use the same 20 kHz period and independent CCR registers.
- No heap, blocking delay, busy wait, ISR logging, or unbounded queue is
  permitted.
- Tick comparisons use unsigned subtraction and counters saturate.

## Failure Behavior

| Failure | Required behavior |
|---|---|
| Wrong profile or missing board symbol | Compile fails with an English configuration error |
| Generated ADC/DMA mismatch | Analog adapter not ready; startup remains fail closed under the existing required-module policy |
| One PWM timer/channel fails to start | Complete eight-channel bank is zeroed/stopped and not ready |
| Output driver fault/read failure | Driver disabled, both commands low, output-control fault active |
| Digital input read unavailable | Interlock reported active; RUN prohibited |
| Service input unavailable | Maintenance authorization remains locked |
| CAN is not normal in custom build | `CanService_Init()` fails; no external-CAN readiness claim |
| Channel-one analog abnormal/stale | Published diagnostically; no new global fault ID is invented |

## Interfaces

```text
ControllerHardwareProfile
  -> board identity, static-configuration validation, channel counts
  -> board GPIO callbacks used by SafetyInput, OutputControl, StatusIndicator

ADC1 DMA callback
  -> AnalogMonitor bounded pending pair
  -> AnalogInputBank channels 0 and 1

TIM8/TIM1
  -> PwmControl logical channels 0..7
```

## Acceptance Criteria

- requirements, design, test plan, and static HAL configuration specification
  exist before code;
- default NUCLEO host and ARM builds remain clean;
- every custom application path is compiled and host-tested with fake HAL
  resources before target implementation;
- the shared direct HAL VET6 profile produces clean direct, relocated, and
  bootloader ARM images with exact layout gates;
- external-CAN, ADC accuracy, all output safe paths, eight PWM pins, service
  input, indicators, storage, UART, RS-485, watchdog, boot and recovery are
  verified on the assembled board before being marked PASS;
- no merge to `main` occurs without explicit user authorization.

## Assumptions and Open Questions

- The purchased schematic/netlist and component choices are immutable for this
  software phase.
- BOOT0 and the PC13 service input are physically separate as shown by the
  frozen netlist.
- Exact analog calibration values will be measured during bring-up and stored
  using runtime configuration; defaults are engineering starting points, not
  accuracy claims.
- Independent remote control for the two low-side outputs remains a future
  protocol decision if the user needs it.
- The user's latest authorization replaces the earlier CubeMX-only ownership
  rule. The checked-in HAL initialization becomes authoritative and CubeMX
  regeneration is prohibited unless this decision is explicitly reopened.
