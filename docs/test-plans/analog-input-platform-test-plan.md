# Industrial Analog Input Platform Test Plan

## Document Status

Status: EXECUTED FOR SOFTWARE/CURRENT-PA0 SCOPE

The generic bank, development PA0 adapter, and custom two-rank DMA software path
are host-testable. User-generated PA1 hardware configuration, field accuracy,
isolation, calibration, surge, and EMC remain HIL REQUIRED.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| AIN-BLD-001 | All | Changes complete | `git diff --check` | No whitespace errors | build | None | PASS |
| AIN-BLD-002 | All | ARM toolchain | Clean configure/build | Warning-free ELF | build | No target | PASS |
| AIN-BLD-003 | HR-001, HR-009 | Source/generated files | Inspect `.ioc`, `adc.c`, GPIO and PA1 | No generated change; PA1 not acquired | static | None | PASS |
| AIN-BLD-004 | Timing/resources | Source | Search heap, delay, busy wait and ISR business | No forbidden path | static | None | PASS |
| AIN-BLD-005 | Architecture | Source | Inspect dependencies | Bank has no HAL/fault/UART/CAN dependency | static | None | PASS |
| AIN-BLD-006 | CAN architecture | Source | Search RX calls and wire definitions | Dispatcher ownership/layouts unchanged | static | None | PASS |

## Analog Input Bank Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| AIN-HOST-001 | FR-001, FR-002 | Reset bank | Null config, count 0 or 3 | Initialization rejected | host unit | No hardware | PASS |
| AIN-HOST-002 | FR-002 | Two-channel config | Bad unit/raw/gain/threshold/timeouts | Each invalid config rejected | host unit | None | PASS |
| AIN-HOST-003 | FR-004, FR-005 | Valid bank | Initialize | Both invalid and initializing | host unit | None | PASS |
| AIN-HOST-004 | FR-009 | Valid bank | Invalid channel/raw/null snapshot | Reject/count; filter unchanged | host unit | None | PASS |
| AIN-HOST-005 | FR-004 | Empty channel | Submit 15 samples | Filter updates; remains invalid | host unit | None | PASS |
| AIN-HOST-006 | FR-003, FR-004 | Empty channel | Submit 16 known samples | Exact average/rounding; valid normal | host unit | None | PASS |
| AIN-HOST-007 | FR-003 | Extreme gain/offset | Submit full window | Saturates `INT32_MIN/MAX` | host unit | None | PASS |
| AIN-HOST-008 | FR-005 | Valid normal | Exact min and max | Both normal | host unit | None | PASS |
| AIN-HOST-009 | FR-006 | Valid normal | Under shorter than duration | Public state stays normal | host unit | None | PASS |
| AIN-HOST-010 | FR-006 | Pending under | Reach exact duration | Under-range once | host unit | None | PASS |
| AIN-HOST-011 | FR-006 | Abnormal | Submit normal | Candidate cancels; normal immediately | host unit | None | PASS |
| AIN-HOST-012 | FR-006 | Pending under | Switch to over | Confirmation restarts | host unit | None | PASS |
| AIN-HOST-013 | FR-010 | Two channels | Interleave distinct samples | Filters/units/states independent | host unit | None | PASS |
| AIN-HOST-014 | FR-007 | No samples | Reach exact timeout | Invalid stale; counted once | host unit | None | PASS |
| AIN-HOST-015 | FR-007 | Valid channel | Stop until timeout | Invalid/stale; ever-valid preserved | host unit | None | PASS |
| AIN-HOST-016 | FR-008 | Stale channel | Submit 1 then 15 samples | Full window required | host unit | None | PASS |
| AIN-HOST-017 | FR-007 | Tick near wrap | Timeout across wrap | Correct transition | host unit | None | PASS |
| AIN-HOST-018 | FR-011 | Known state | Copy snapshots/null destination | Exact copy/null rejected | host unit | None | PASS |
| AIN-HOST-019 | Diagnostics | Low test counter max | Repeat events | Counters saturate | host unit | None | PASS |
| AIN-HOST-020 | Diagnostics | Enum values/invalid casts | String helpers | Stable English/`UNKNOWN` | host unit | None | PASS |

## Current Adapter and Fault Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| AIN-ADP-001 | FR-012 | Fake HAL/ADC | Initialize | One channel with exact profile | host integration | Fake ADC | PASS |
| AIN-ADP-002 | FR-012 | Initialized | Process at 9/10 ms | Start only at exact period | host integration | Fake ADC | PASS |
| AIN-ADP-003 | FR-014 | Start rejected | Process periods | Counted; no busy-loop retry | host integration | Fake ADC | PASS |
| AIN-ADP-004 | SR-001 | ADC1/foreign callbacks | Complete conversion | ADC1 accepted; foreign/null ignored | host integration | Fake ISR | PASS |
| AIN-ADP-005 | FR-013 | 16 known samples | Process | Legacy conversion/filter exact | host integration | Fake ADC | PASS |
| AIN-ADP-006 | SR-005 | Valid normal | Persistent low samples | Undervoltage requested once | host integration | Fake fault | PASS |
| AIN-ADP-007 | SR-005 | Valid normal | Persistent high samples | Overvoltage requested once | host integration | Fake fault | PASS |
| AIN-ADP-008 | SR-003 | Never valid | Remain stale | No startup invalid fault | host integration | None | PASS |
| AIN-ADP-009 | SR-002 | Previously valid | Stop past timeout | Invalid fault requested once | host integration | Fake fault | PASS |
| AIN-ADP-010 | SR-004 | Analog fault | Abnormal then recover | Clear rejected until valid normal | host integration | Fake fault | PASS |
| AIN-ADP-011 | FR-014 | ADC error/overwrite | Invoke callbacks | Counters saturate; busy clears | host integration | Fake ISR | PASS |
| AIN-ADP-012 | FR-013 | Snapshot states | Protocol helpers | Existing bytes unchanged | host unit | No wire change | PASS |

## Regression Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| AIN-REG-001 | Existing modules | Host build | Complete CTest | All existing/new pass | host unit | None | PASS |
| AIN-REG-002 | FR-013 | Protocol tests | GET_ANALOG/telemetry | Exact channel-zero layouts unchanged | host unit | None | PASS |
| AIN-REG-003 | Current profile | Identified target | Flash/boot | ADC1_IN0 ready; PA1 unconfigured | target | No field voltage | PASS |
| AIN-REG-004 | Diagnostics | Target booted | UART `a` | Read-only coherent state/counters | manual target | No clear | PASS |
| AIN-REG-005 | Existing CAN | Safe state | UART `k`, reset, `g` | Raw and 25 cases pass | loopback | No RUN/output | PASS |
| AIN-REG-006 | SR-006 | Before/after | UART `p`, `d`, `o`, `v` | No diagnostic actuation; real fault authoritative | manual | Read-only | PASS |

## Future Hardware HIL Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| AIN-HIL-001 | HR-001, HR-009 | User future profile | Review ADC ranks/DMA/GPIO/NVIC | PA0/PA1 unique and ordered | review/HIL | No field signal | HIL REQUIRED |
| AIN-HIL-002 | HR-002–HR-006 | Reviewed PCB | Inspect scaling/shunt/buffer/protection | Matches approved design | manual HIL | Current limited | HIL REQUIRED |
| AIN-HIL-003 | HR-003 | Calibrated voltage source | Sweep 0–headroom | Accuracy/threshold/noise pass | controlled HIL | Protected source | HIL REQUIRED |
| AIN-HIL-004 | HR-004 | Calibrated current source | Sweep 0–24 mA | Accuracy/burden/threshold pass | controlled HIL | Observe power | HIL REQUIRED |
| AIN-HIL-005 | FR-015 | Current loop | Open/short wiring | Required diagnostics/safe fault | controlled HIL | Fused source | HIL REQUIRED |
| AIN-HIL-006 | HR-008 | MCU off/reset | Apply field inputs | No parasitic power/damage/output | controlled HIL | Measure injection | HIL REQUIRED |
| AIN-HIL-007 | Calibration | Precision fixture | Two-point/temperature | Error budget passes | controlled HIL | FRAM later | HIL REQUIRED |
| AIN-HIL-008 | HR-006 | Other peripherals active | Measure noise/crosstalk | Within budget | controlled HIL | Capture evidence | HIL REQUIRED |
| AIN-HIL-009 | HR-007 | Isolation decision | Common-mode/withstand | Approved boundary passes | certified HIL | High voltage | HARDWARE REQUIRED |
| AIN-HIL-010 | Protection | Final PCB | ESD/EFT/surge | Recorded without overclaim | certified lab | Formal plan | HARDWARE REQUIRED |

## Execution Rules

- No target test enters RUNNING, clears a real fault, or drives outputs.
- PA1/scan/DMA are not hand-written outside CubeMX.
- Host math does not prove electrical accuracy.
- Real analog faults are preserved, not cleared for diagnostics.

## 2026-07-26 Custom-Profile Addendum

The custom profile added a warnings-as-errors host adapter test covering two
ordered DMA samples, exact millivolt/microamp scaling, channel independence,
channel-zero compatibility, pending overwrite, invalid sequence length, ADC
error, and scheduled start failure. This path passed as part of the 47/47 CTest
regression. `AIN-HIL-001` remains HIL REQUIRED because the VET6 CubeMX output
has not yet been generated or reviewed; host fakes do not prove PA1 routing or
DMA/NVIC configuration.
