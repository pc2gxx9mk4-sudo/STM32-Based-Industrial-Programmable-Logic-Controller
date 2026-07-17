# Digital Input Bank Test Plan

## Document Status

Status: FROZEN BEFORE IMPLEMENTATION

The reusable bank and PC13 adapter are host-testable. PC0–PC3, 24 V receiver,
field wiring, thresholds, and noise tests remain HIL REQUIRED.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DIN-BLD-001 | All | Changes complete | `git diff --check` | No whitespace errors | build | None | NOT RUN |
| DIN-BLD-002 | All | ARM toolchain available | Clean configure/build | Warning-free ELF | build | No target | NOT RUN |
| DIN-BLD-003 | HR-001, HR-007 | Source and `.ioc` available | Inspect PC0–PC3 references and generated GPIO | No future-pin read/configuration added | static | None | NOT RUN |
| DIN-BLD-004 | Timing/resources | Source available | Search heap, `HAL_Delay`, EXTI input business logic | No forbidden path | static | None | NOT RUN |
| DIN-BLD-005 | Architecture | Source available | Inspect fault activation ownership | Bank has no FaultManager dependency; SafetyInput uses FaultManager | static | None | NOT RUN |

## Digital Input Bank Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DIN-HOST-001 | FR-002 | Reset module | Null config or callback | Initialization rejected | host unit | No hardware | NOT RUN |
| DIN-HOST-002 | FR-001, FR-002 | Reset module | Counts 0 and 5 | Initialization rejected | host unit | No hardware | NOT RUN |
| DIN-HOST-003 | FR-002 | Reset module | Invalid polarity/zero or >60000 ms interval | Initialization rejected | host unit | No hardware | NOT RUN |
| DIN-HOST-004 | FR-003 | Four readable inactive channels | Initialize | Ready; valid; debounced inactive | host unit | No hardware | NOT RUN |
| DIN-HOST-005 | FR-003 | Callback fails on one initial channel | Initialize | Entire initialization fails; not ready | host unit | No hardware | NOT RUN |
| DIN-HOST-006 | FR-005 | Active-high channel | Hold high for activation interval | Changes exactly at boundary | host unit | No hardware | NOT RUN |
| DIN-HOST-007 | FR-005 | Active-low channel | Hold low for activation interval | Changes exactly at boundary | host unit | No hardware | NOT RUN |
| DIN-HOST-008 | FR-004 | Candidate toggles before boundary | Repeated bounce | No debounced transition | host unit | No hardware | NOT RUN |
| DIN-HOST-009 | FR-005 | Active channel, asymmetric config | Release before/at deactivation boundary | Uses deactivation interval exactly | host unit | No hardware | NOT RUN |
| DIN-HOST-010 | FR-004 | Four configured channels | Toggle one channel | Other candidate/timers/states unchanged | host unit | No hardware | NOT RUN |
| DIN-HOST-011 | FR-004 | Four configured channels | Simultaneous independent changes | All mature according to own intervals | host unit | No hardware | NOT RUN |
| DIN-HOST-012 | FR-006 | Valid active/inactive channels | Fail one runtime read | Only that channel invalid; failure count +1 | host unit | No hardware | NOT RUN |
| DIN-HOST-013 | FR-007 | Invalid channel | Restore stable same value | Remains invalid until full interval, then recovers | host unit | No hardware | NOT RUN |
| DIN-HOST-014 | FR-007 | Invalid recovery pending | Change value or fail again | Recovery timer restarts | host unit | No hardware | NOT RUN |
| DIN-HOST-015 | Timing | Candidate starts near `UINT32_MAX` | Advance across wrap | Exact interval boundary preserved | host unit | No hardware | NOT RUN |
| DIN-HOST-016 | FR-008 | Known states/counters | Copy bank/channel snapshots | Exact bounded fields; invalid index rejected | host unit | No hardware | NOT RUN |
| DIN-HOST-017 | Failure behavior | Counter at test saturation limit | Repeated transitions/failures | Counters remain saturated | host unit | No hardware | NOT RUN |

## Safety Adapter Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DIN-SAFE-001 | FR-009 | PC13 released/high | Initialize and process | Ready, valid, inactive, no fault | host integration | Fake GPIO/fault manager | NOT RUN |
| DIN-SAFE-002 | SR-002 | Released initial state | Press/low for 29 then 30 ms | Fault activates only at 30 ms | host integration | Fake GPIO/fault manager | NOT RUN |
| DIN-SAFE-003 | FR-004 | Released initial state | Bounce press/release | No fault before stable interval | host integration | Fake GPIO/fault manager | NOT RUN |
| DIN-SAFE-004 | SR-003 | Safety fault latched | Release for 30 ms | Input inactive; fault remains latched | host integration | Fake fault manager | NOT RUN |
| DIN-SAFE-005 | SR-001 | Adapter not initialized | Query active state | Returns active fail-safe | host integration | No hardware | NOT RUN |
| DIN-SAFE-006 | SR-002 | Another fault already active | Interlock becomes active | No fault overwrite; active state remains visible | host integration | Fake fault manager | NOT RUN |

## Regression Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DIN-REG-001 | Existing PWM safety | Host build | Run PWM suite | 317 assertions pass | host unit | Mock timer | NOT RUN |
| DIN-REG-002 | Existing CAN | Host build | Run all existing CTest suites | All pass | host unit | No hardware | NOT RUN |
| DIN-REG-003 | FR-009 | Identified current board | Flash loopback firmware and boot | STANDBY; no unintended safety fault with B1 released | target | Do not press B1 | NOT RUN |
| DIN-REG-004 | FR-010 | Current board booted | UART `i` | One valid PC13 channel, inactive | manual target | Read-only | NOT RUN |
| DIN-REG-005 | Existing CAN | Safe target state | UART `k`, then `g` | Raw and 25-case protocol suites PASS | internal loopback | No RUN/fault clear/duty | NOT RUN |
| DIN-REG-006 | SR-005 | Before/after diagnostics | UART `p`, `d`, `v` | STANDBY/no fault/all PWM zero | manual target | No actuator command | NOT RUN |

## Future Hardware HIL Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DIN-HIL-001 | HR-001, HR-007 | User-generated custom profile | Review `.ioc`, `main.h`, `gpio.c` | PC0–PC3 unique inputs; PC13 service button | review/HIL | No 24 V applied | HIL REQUIRED |
| DIN-HIL-002 | HR-002–HR-006 | Assembled reviewed front end | Power-off inspection and rail checks | Correct isolation, values, polarity, bias, creepage | manual HIL | Current-limited bring-up | HIL REQUIRED |
| DIN-HIL-003 | HR-003 | Calibrated source | Sweep each field input voltage/current | Selected IEC type ON/OFF thresholds pass | HIL | Protected source only | HIL REQUIRED |
| DIN-HIL-004 | FR-004, FR-005 | Four protected inputs | Toggle channels independently | Correct state and debounce timing | HIL | No output load | HIL REQUIRED |
| DIN-HIL-005 | HR-005, SR-002 | Healthy interlock loop | Open loop/remove receiver drive | Fault and immediate safe-off | controlled HIL | Maintenance fixture required | HIL REQUIRED |
| DIN-HIL-006 | HR-004 | MCU reset/unpowered receiver cases | Cycle/reset supplies | Interlock defaults to trip; no floating state | HIL | Isolate actuators | HIL REQUIRED |
| DIN-HIL-007 | Robustness | Protected test fixture | Noise/burst near threshold | No false acceptance; diagnostics bounded | HIL | Defined injection limits | HIL REQUIRED |
| DIN-HIL-008 | Protection boundary | Final PCB plan | ESD/EFT/surge tests | Results recorded; no unearned compliance claim | certified lab/HIL | Formal test plan required | HARDWARE REQUIRED |

## Execution Rules

- A host callback result cannot validate a 24 V receiver or threshold.
- PC0–PC3 shall not be enabled by hand-editing generated GPIO code.
- No automated target test shall activate or clear the real safety fault.
- An invalid interlock observation is never converted to inactive to make a
  test pass.
