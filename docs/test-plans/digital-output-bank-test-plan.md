# Digital Output Bank Test Plan

## Document Status

Status: FROZEN BEFORE IMPLEMENTATION

The generic bank and current PB5 adapter are host-testable. Future PB4–PB7,
DRV8803, 24 V loads, current, thermal behavior, transient protection, and
physical shutdown timing remain HIL REQUIRED.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DOUT-BLD-001 | All | Changes complete | `git diff --check` | No whitespace errors | build | None | NOT RUN |
| DOUT-BLD-002 | All | ARM toolchain available | Clean configure/build | Warning-free ELF | build | No target | NOT RUN |
| DOUT-BLD-003 | HR-001, HR-009 | Source and `.ioc` available | Inspect PB4/PB6/PB7 and generated GPIO/EXTI | No future-pin configuration or reference added | static | None | NOT RUN |
| DOUT-BLD-004 | Timing/resources | Source available | Search heap, delay, busy wait, GPIO init, ISR business logic | No forbidden path | static | None | NOT RUN |
| DOUT-BLD-005 | Architecture | Source available | Inspect state and fault ownership | Bank has no HAL/state/fault dependency; adapter owns policy | static | None | NOT RUN |
| DOUT-BLD-006 | CAN architecture | Source available | Search `CanService_TryReceive()` callers | Dispatcher remains sole application consumer | static | None | NOT RUN |

## Digital Output Bank Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DOUT-HOST-001 | FR-002 | Reset module | Null config or write callback | Initialization rejected | host unit | No hardware | NOT RUN |
| DOUT-HOST-002 | FR-001, FR-002 | Reset module | Counts 0 and 3 | Initialization rejected | host unit | No hardware | NOT RUN |
| DOUT-HOST-003 | FR-003 | Future-style callbacks | Initialize | Disable occurs before every channel-off write | host unit | Callback trace | NOT RUN |
| DOUT-HOST-004 | FR-003 | Disable callback fails | Initialize | All channel-off attempts still occur; not ready | host unit | Callback trace | NOT RUN |
| DOUT-HOST-005 | FR-003 | One initial channel write fails | Initialize | Remaining off writes attempted; driver disabled; not ready | host unit | Callback trace | NOT RUN |
| DOUT-HOST-006 | FR-004 | Ready bank | Set valid request | Requested changes; no callback invoked | host unit | No hardware | NOT RUN |
| DOUT-HOST-007 | FR-004 | Ready bank | Invalid channel or unready request | Rejected; state unchanged; invalid count +1 | host unit | No hardware | NOT RUN |
| DOUT-HOST-008 | FR-006 | Two requests and disabled driver | Process permitted | Both channel writes precede enable; applied after success | host unit | Callback trace | NOT RUN |
| DOUT-HOST-009 | FR-004 | Enabled two-channel bank | Change one request | Independent states preserved; unrelated active channel is not globally blanked | host unit | No hardware | NOT RUN |
| DOUT-HOST-010 | FR-005, SR-001 | Applied outputs active | Process permission false | Disable first; both requests/applied cleared; both off writes | host unit | No hardware | NOT RUN |
| DOUT-HOST-011 | SR-001 | Active outputs | Explicit force-safe-off | Bounded disable/off order and supplied reason recorded | host unit | No hardware | NOT RUN |
| DOUT-HOST-012 | FR-007 | Channel write fails during apply | Process | Disable and all-off rollback; no applied output remains | host unit | Callback trace | NOT RUN |
| DOUT-HOST-013 | FR-007 | Writes succeed, enable fails | Process | All-off rollback; bank not ready | host unit | Callback trace | NOT RUN |
| DOUT-HOST-014 | FR-008 | Fault callback fails | Process | Immediate all-off; fault sample invalid; failure returned | host unit | No hardware | NOT RUN |
| DOUT-HOST-015 | FR-008 | Fault callback reports active | Process | Immediate all-off; fault active visible; failure returned | host unit | No hardware | NOT RUN |
| DOUT-HOST-016 | FR-008 | Prior transient fault, then inactive | Reinitialize/process | No automatic request restore; explicit new request required | host unit | No hardware | NOT RUN |
| DOUT-HOST-017 | FR-006 | No active requests | Process permitted | Global driver remains disabled | host unit | No hardware | NOT RUN |
| DOUT-HOST-018 | FR-009 | Known state/counters | Copy snapshot and null destination | Exact fields copied; null rejected | host unit | No hardware | NOT RUN |
| DOUT-HOST-019 | Failure behavior | Low test counter maximum | Repeated events/failures | Every diagnostic counter saturates | host unit | No hardware | NOT RUN |
| DOUT-HOST-020 | Resource behavior | Already safe bank | Repeated false-permission process | No repeated writes or safe-off count growth | host unit | No hardware | NOT RUN |

## Current Adapter and State-Machine Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DOUT-SAFE-001 | FR-010 | Fake PB5 initially high | Initialize adapter | PB5 commanded low; one-channel bank ready | host integration | Fake GPIO | NOT RUN |
| DOUT-SAFE-002 | FR-010 | STANDBY/no fault | Process | PB5 remains low | host integration | Fake GPIO | NOT RUN |
| DOUT-SAFE-003 | FR-010 | RUNNING/no fault | Process | PB5 becomes high only during normal process | host integration | Fake GPIO | NOT RUN |
| DOUT-SAFE-004 | SR-004 | RUNNING with PB5 high | Activate existing fault condition/process | PB5 becomes low; request/applied cleared | host integration | Fake GPIO/fault manager | NOT RUN |
| DOUT-SAFE-005 | SR-001 | PB5 high | Call adapter force-safe-off | GPIO is low before return | host integration | Fake GPIO | NOT RUN |
| DOUT-SAFE-006 | SR-002 | State machine RUNNING | STOP event | Output and PWM force-safe-off called before STANDBY publish | host integration | Fake outputs/timer | NOT RUN |
| DOUT-SAFE-007 | SR-002 | State machine RUNNING/STANDBY | Critical-fault event | Output and PWM force-safe-off called before FAULT publish | host integration | Fake outputs/timer | NOT RUN |
| DOUT-SAFE-008 | SR-003 | Output-control fault | Attempt clear while bank invalid/fault active | Clear rejected | host unit | Fake fault callbacks | NOT RUN |
| DOUT-SAFE-009 | Fault mapping | Local output-control fault | Encode CAN fault | Existing INTERNAL_MONITOR wire value returned | host unit | No protocol layout change | NOT RUN |

## Regression Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DOUT-REG-001 | Existing PWM | Host build | Run PWM/state suite | Existing behavior plus output-safe-off assertions pass | host unit | Mock timer/GPIO | NOT RUN |
| DOUT-REG-002 | Existing inputs/CAN | Host build | Run complete CTest suite | All existing 1,007 assertions plus new tests pass | host unit | No hardware | NOT RUN |
| DOUT-REG-003 | FR-010 | Identified current board | Flash and boot | STANDBY; PB5 low; no unintended output fault | target | No load connected | NOT RUN |
| DOUT-REG-004 | FR-011 | Current board booted | UART `o` | One ready channel, requested/applied zero | manual target | Read-only | NOT RUN |
| DOUT-REG-005 | Existing CAN | Safe target state | UART `k`, reset, then `g` | Raw and 25-case suites PASS | internal loopback | No RUN/fault clear/output request | NOT RUN |
| DOUT-REG-006 | SR-005 | Before/after diagnostics | UART `p`, `d`, `o`, `v` | STANDBY/no fault/all digital and PWM outputs zero | manual target | Read-only | NOT RUN |

## Future Hardware HIL Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| DOUT-HIL-001 | HR-001, HR-009 | User-generated future profile | Review `.ioc`, GPIO, EXTI, NVIC | PB4 fault, PB5 disable-high, PB6/PB7 low and unique | review/HIL | No 24 V/load | HIL REQUIRED |
| DOUT-HIL-002 | HR-002–HR-008 | Assembled reviewed PCB | Power-off inspection | Correct part, pulls, clamp, protection, grounding, thermal layout | manual HIL | Current-limited bring-up | HIL REQUIRED |
| DOUT-HIL-003 | HR-004, SR-004 | MCU reset/unpowered | Apply field power with load fixture | Driver disabled and both terminals inactive | HIL | Protected low-energy loads | HIL REQUIRED |
| DOUT-HIL-004 | FR-004 | Two protected resistive loads | Command channels independently | Correct channel only; no coupling | controlled HIL | Maintenance interlock | HIL REQUIRED |
| DOUT-HIL-005 | SR-001, SR-002 | Active output fixture | Stop/fault/lease loss/bus-off | Both outputs disable within measured limit | controlled HIL | Capture scope evidence | HIL REQUIRED |
| DOUT-HIL-006 | HR-005, SR-003 | Active protected output | Controlled short/overcurrent | nFAULT latched; global disable; FAULT; no auto restart | controlled HIL | Fused current-limited supply | HIL REQUIRED |
| DOUT-HIL-007 | HR-006 | Rated inductive load | Repeated switch-off | Clamp voltage/energy and decay remain within design | controlled HIL | Differential probe required | HIL REQUIRED |
| DOUT-HIL-008 | HR-003 | Thermal chamber or instrumented fixture | Both channels at rated current | Junction/PCB/connector margins pass | HIL | Thermal shutdown is not rating proof | HIL REQUIRED |
| DOUT-HIL-009 | Diagnostics | Fault fixture | Overcurrent and overtemperature cases | Common fault visible; limitations documented | HIL | Do not defeat protection | HIL REQUIRED |
| DOUT-HIL-010 | Protection boundary | Final PCB | ESD/EFT/surge testing | Recorded result without unearned compliance claim | certified lab/HIL | Formal test plan required | HARDWARE REQUIRED |

## Execution Rules

- No automated target test enters RUNNING or commands a digital output active.
- No PB4/PB6/PB7 configuration is hand-written outside CubeMX.
- Callback success proves software ordering only, not a 24 V output rating.
- A driver fault is never cleared or converted to healthy solely to make a
  diagnostic pass.
- Physical short, inductive, current, thermal, and latency tests require a
  reviewed, fused, current-limited fixture.
