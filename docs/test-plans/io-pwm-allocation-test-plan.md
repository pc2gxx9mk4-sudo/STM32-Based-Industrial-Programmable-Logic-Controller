# I/O and Multi-Channel PWM Allocation Test Plan

## Document Status

Status: SAFE EXECUTABLE TESTS COMPLETE; CONTROLLED HIL OPEN

Default on-target tests shall not enter RUNNING, clear a real fault, or request
nonzero PWM. Tests that create waveforms are classified as controlled HIL.

## Test Environment Baseline

- Repository root: `~/Projects/industrial-controller`
- Firmware root: `firmware/Industrial_Controller`
- Current board: NUCLEO-F446RE with PA8 physically forced to ground
- Future board: STM32F446RET6 LQFP64 custom PCB, not yet available
- Build: ARM GCC, CMake, Ninja, Debug configuration
- Target console: USART2 through ST-Link VCP at 115200 baud

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Initial status |
|---|---|---|---|---|---|---|---|
| IO-PWM-T-001 | FR-002, FR-003, FR-010 | DS10693 and UM1724 available | Cross-check every PWM pin and Nucleo connector | TIM8 PC6–PC9 and TIM1 PA8–PA11 mappings match official tables | Manual document review | No hardware drive | PASS, 2026-07-16 |
| IO-PWM-T-002 | FR-010, FR-011 | Frozen pin table | Check duplicate active pins and peripheral conflicts | No active pin is assigned twice; every product function is allocated | Manual document review | No hardware drive | PASS, 2026-07-16 |
| IO-PWM-T-003 | FR-012, SR-004 | User completes CubeMX checklist | Run CubeMX conflict check | No conflicts; TIM1 disabled; TIM8 CH1–CH4 selected | Manual / CubeMX | Do not connect a load | NOT RUN — generation completed, but conflict-check UI output was not captured |
| IO-PWM-T-004 | FR-012, SR-004 | Generated code exists | Review `.ioc`, GPIO, TIM, MSP, `main.c`, CMake diff | Only intended generated changes; PA8 is not an output | Static review | Do not flash before PASS | PASS, 2026-07-17; stale `functionlistsort` metadata recorded |
| IO-PWM-T-005 | FR-009 | Generated code exists | Inspect `OUTPUT_ENABLE` generated label and initial level | PB5 is active-high output, initial Low; PC7 is TIM8_CH2 | Static review | Output stage disconnected | PASS, 2026-07-17 |
| IO-PWM-T-006 | FR-002, FR-004 | Application integration complete | Clean configure and ARM GCC build | Build and link pass with no warnings | Build | No hardware drive | PASS, 2026-07-17 |
| IO-PWM-T-007 | SR-001, SR-003 | Host HAL/timer fakes available | Initialize all channels successfully and with one injected start failure | Success starts all at CCR=0; failure zeros all and reports not ready | Host unit test | No hardware | PASS, 2026-07-17 |
| IO-PWM-T-008 | FR-005, FR-006 | Host unit harness | Set valid duties on each channel; request invalid duty/index | Valid channel changes only its target; invalid input changes nothing | Host unit test | No hardware | PASS, 2026-07-17 |
| IO-PWM-T-009 | FR-007, TR-001, TR-002 | Host unit harness | Advance fake tick across normal intervals and wraparound | Each channel ramps independently; no blocking; wraparound is correct | Host unit test | No hardware | PASS, 2026-07-17 |
| IO-PWM-T-010 | SR-002, TR-003 | Nonzero fake requested/applied/CCR state | Call `PwmControl_ForceSafeOff()` | Every requested/applied value and CCR becomes zero in the same call | Host unit test | No hardware | PASS, 2026-07-17 |
| IO-PWM-T-011 | SR-002 | Integrated state, lease, and PWM modules | Simulate STOP, fault, release, and lease timeout | Each path synchronously invokes all-channel safe-off | Host integration test | Nonzero target only in host/HIL | NOT RUN — STOP/fault host portions PASS; combined nonzero release/timeout case remains HIL/host work |
| IO-PWM-T-012 | FR-008 | CAN Phase 2 regression suite | Execute existing 21-case diagnostic | All 21 tests pass; SET_PWM_DUTY layout is unchanged | Internal loopback | Suite remains zero-duty/STANDBY | PASS, 21/21, 2026-07-17 |
| IO-PWM-T-013 | SR-001, SR-004 | Correct Nucleo identified; no load connected | Flash, reset, inspect UART state and timer CCRs | STANDBY; all requested/applied/CCR values zero; TIM1 inactive | On-target safe diagnostic | PA8 must already be unconfigured | PASS, 2026-07-17 |
| IO-PWM-T-014 | SR-004 | Firmware from T-013 running | Inspect PA8 configuration and, if useful, measure without driving | PA8 is not alternate-function output and TIM1 counter/channel is disabled | On-target manual | Do not attempt nonzero PA8 test | PASS by target register diagnostic, 2026-07-17 |
| IO-PWM-T-015 | FR-009, SR-001 | Firmware from T-013 running | Inspect PB5 before RUNNING | PB5 remains Low in STANDBY and FAULT | On-target register diagnostic | No output load | PASS in STANDBY and analog FAULT, 2026-07-17 |
| IO-PWM-T-016 | FR-002, FR-004 | Logic analyzer only; no actuator connected | Enable the four TIM8 channels at approved test duties | PC6–PC9 each produce the corresponding PWM waveform near 20 kHz | HIL | Logic-analyzer load only | PASS, 2026-07-17; user-confirmed all four outputs, captured channel 75% at 20.067 kHz |
| IO-PWM-T-017 | FR-006, FR-007 | Controlled HIL as T-016 | Apply different duties to all four TIM8 channels | Independent duty values with one shared frequency and expected ramp | HIL | Logic-analyzer load only | PASS, 2026-07-17; user-confirmed corresponding four-channel waveforms |
| IO-PWM-T-018 | SR-002, TR-003 | Controlled HIL with nonzero TIM8 outputs | Trigger STOP, fault, lease release, and lease timeout separately | All active waveforms cease immediately; measured latency recorded | HIL | HIL REQUIRED; no actuator | NOT RUN |
| IO-PWM-T-019 | FR-003, SR-006, SR-008 | Future custom PCB exists | CubeMX review and power-off electrical continuity review | TIM1/TIM8 pins, BREAK nets, and VDDUSB supply match approved schematic | Manual / HIL | FUTURE HARDWARE REQUIRED | NOT RUN |
| IO-PWM-T-020 | SR-006 | Future output drivers and PCB exist | Assert each hardware BREAK source while PWM is active | Associated advanced-timer bank is forced inactive independent of main loop | HIL | FUTURE HIL REQUIRED | NOT RUN |
| IO-PWM-T-021 | FR-010 | Final PCB schematic available | Review protection, buffer defaults, boot, SWD, reset, and chip-select bias | Electrical boundary and default-off behavior approved | Manual design review | Required before PCB order | NOT RUN |
| IO-PWM-T-022 | Acceptance criteria | All executable tests complete | Run `git diff --check`, clean build, tests, and inspect Git status | Evidence recorded; unavailable hardware tests remain explicitly classified | Build / review | No overclaiming | PASS, 2026-07-17 |
| IO-PWM-T-023 | FR-013, SR-007 | Integrated UART diagnostic, STANDBY | Use `n` repeatedly and request status | Selection cycles 0–3 and wraps to 0; no duty or state changes | On-target safe diagnostic | Remain in STANDBY; no waveform | PASS, 2026-07-17 |

## Manual Review Evidence Collected Before Implementation

The initial repository and documentation review, before CubeMX generation,
established:

- current `.ioc` configures only TIM1_CH1 on PA8;
- current application hard-codes `htim1` and `TIM_CHANNEL_1`;
- current `OUTPUT_ENABLE` is PC7;
- the STM32F446 datasheet maps TIM8_CH1–CH4 to PC6–PC9 and TIM1_CH1–CH4
  to PA8–PA11;
- the Nucleo manual exposes PC6, PC8, and PC9 on CN10 and PC7 on both D9
  and CN10;
- TIM1 and TIM8 each provide four capture/compare/PWM channels.

This evidence freezes the design direction. It does not replace CubeMX,
generated-code, build, or target execution evidence.

## Required Result Record

After implementation, create:

`docs/test-results/io-pwm-allocation-<date>.md`

The record shall include:

- date/time and branch/commit;
- exact CubeMX version and firmware package;
- generated diff summary;
- ARM GCC and CMake/Ninja versions;
- clean build commands and complete result;
- target identity and ST-Link voltage before flash;
- UART commands and actual output;
- host test command and actual output;
- per-channel oscilloscope/logic-analyzer settings and measured results;
- explicit PASS, FAIL, NOT RUN, BLOCKED, or HARDWARE REQUIRED status;
- follow-up actions for every non-PASS item.
