# External CAN Interface Test Plan

## Document Status

Status: EXECUTED FOR AVAILABLE SOFTWARE AND INTERNAL-LOOPBACK SCOPE

No external CAN hardware is currently available. Host tests and the existing
MCU-internal loopback are executable. Physical-bus rows remain HIL REQUIRED.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-PHY-BLD-001 | All | Changes complete | `git diff --check` | No whitespace errors | build | None | PASS |
| CAN-PHY-BLD-002 | All | ARM toolchain available | Clean configure/build | Warning-free ELF | build | No target | PASS |
| CAN-PHY-BLD-003 | FR-009 | Source tree available | Search `CanService_TryReceive` | Dispatcher only application caller | static | None | PASS |
| CAN-PHY-BLD-004 | HR-001, HR-006 | DS10693 and pin plan available | Review complete LQFP64 allocation | No duplicate/unbonded assignment | static | No hardware | PASS |
| CAN-PHY-BLD-005 | Timing/resources | Runtime source available | Search heap, `HAL_Delay`, busy wait | No forbidden path | static | None | PASS |
| CAN-PHY-BLD-006 | SR-004 | Diagnostic sources available | Inspect start guards | Self-loopback suites reject non-loopback mode | static | No hardware | PASS |

## Host Unit Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-PHY-HOST-001 | FR-001 | Service reset | Initialize with null config | Reject; not initialized or ready | host unit | No hardware | PASS |
| CAN-PHY-HOST-002 | FR-001 | Valid HAL handle | Invalid/duplicate request ID or holdoff | Reject without filter/start | host unit | No hardware | PASS |
| CAN-PHY-HOST-003 | FR-002, FR-005 | Loopback generated config | Initialize | Mode loopback; operational | host unit | No hardware | PASS |
| CAN-PHY-HOST-004 | FR-004 | Loopback generated config | Capture filter | Zero ID/mask accept-all filter | host unit | No hardware | PASS |
| CAN-PHY-HOST-005 | FR-002, FR-003 | Normal config with ABOM/retransmission | Initialize | Mode normal; operational | host unit | No hardware | PASS |
| CAN-PHY-HOST-006 | FR-003 | Normal config ABOM disabled | Initialize | Reject before HAL start | host unit | No hardware | PASS |
| CAN-PHY-HOST-007 | FR-003 | Normal config retransmission disabled | Initialize | Reject before HAL start | host unit | No hardware | PASS |
| CAN-PHY-HOST-008 | FR-002 | Silent or silent-loopback config | Initialize | Reject unsupported mode | host unit | No hardware | PASS |
| CAN-PHY-HOST-009 | FR-004 | Normal valid config | Capture filter fields | Exact three-entry standard-data ID list; fourth entry duplicates control; RTR rejected | host unit | No hardware | PASS |
| CAN-PHY-HOST-010 | Existing behavior | Filter HAL fails | Initialize | Reject, not ready | host unit | No hardware | PASS |
| CAN-PHY-HOST-011 | Existing behavior | HAL start fails | Initialize | Reject, not ready | host unit | No hardware | PASS |
| CAN-PHY-HOST-012 | FR-006, SR-003 | Operational | Set ESR bus-off; process | BUS_OFF, ready false, one entry | host unit | No hardware | PASS |
| CAN-PHY-HOST-013 | SR-003, FR-008 | BUS_OFF | Send and receive attempts | Immediate false; suppression counters increment | host unit | No hardware | PASS |
| CAN-PHY-HOST-014 | FR-007 | BUS_OFF, ESR clears | Process before 1000 ms | HOLD_OFF; still not ready | host unit | No hardware | PASS |
| CAN-PHY-HOST-015 | FR-007 | HOLD_OFF, all errors clear | Reach 1000 ms boundary | OPERATIONAL; recovery counter +1 | host unit | No hardware | PASS |
| CAN-PHY-HOST-016 | FR-007 | HOLD_OFF | Warning/passive appears | Stable timer clears; no recovery | host unit | No hardware | PASS |
| CAN-PHY-HOST-017 | FR-007 | HOLD_OFF | Bus-off reappears | BUS_OFF; new entry; no recovery | host unit | No hardware | PASS |
| CAN-PHY-HOST-018 | FR-007, timing | Tick near `UINT32_MAX` | Clear bus-off across wrap | Correct 1000 ms recovery boundary | host unit | No hardware | PASS |
| CAN-PHY-HOST-019 | FR-008 | Counter at configured saturation limit | Trigger repeated suppression | Counters remain saturated | host unit | Test-only low limit exercises production path | PASS |
| CAN-PHY-HOST-020 | SR-001, SR-002 | Active or absent mocked lease and nonzero PWM | New bus-off entry | Lease cleared when active; safe-off/STANDBY unconditional; no restore | host integration | Mock outputs only | PASS |
| CAN-PHY-HOST-021 | FR-005, FR-008 | Known states | Convert mode/recovery strings | Stable exact diagnostic strings | host unit | No hardware | PASS |

## Firmware Regression Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-PHY-REG-001 | Existing PWM safety | Host build configured | Run PWM suite | Existing 317 assertions pass | host unit | Mock timer | PASS |
| CAN-PHY-REG-002 | Existing telemetry/protocol | Host build configured | Run all CTest | All suites pass | host unit | No hardware | PASS |
| CAN-PHY-REG-003 | Existing raw loopback | Identified board, loopback firmware | UART `k` | PASS without output change | internal loopback | Read-only/non-driving | PASS |
| CAN-PHY-REG-004 | Existing safe protocol suite | STANDBY, no fault, PWM zero | UART `g` | 25/25 PASS | internal loopback | No RUN/fault clear/duty | PASS |
| CAN-PHY-REG-005 | FR-005 | Loopback firmware booted | Observe startup and UART `t` | Mode LOOPBACK, recovery OPERATIONAL | internal loopback | Read-only | PASS |
| CAN-PHY-REG-006 | SR-004 | Before/after diagnostics | UART `p`, `d`, `v` | STANDBY/no fault/PWM and CCR zero | manual | No actuator command | PASS |

## External CAN HIL Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-PHY-HIL-001 | HR-002 to HR-005 | Reviewed isolated adapter/PCB | Inspect assembly and rails | Correct part, isolation, pull-up, protection, termination | HIL | Power-off inspection first | HIL REQUIRED |
| CAN-PHY-HIL-002 | FR-002 to FR-005 | Two nodes, normal firmware | Reset controller | UART NORMAL/OPERATIONAL; no unintended dominant bus | HIL | No load connected | HIL REQUIRED |
| CAN-PHY-HIL-003 | Protocol | Two nodes, correct termination | PING and GET_STATUS | Exact response frames | HIL | STANDBY only | HIL REQUIRED |
| CAN-PHY-HIL-004 | Telemetry | Two nodes | Observe at least 10 s | Correct IDs, payloads, rates, bus load | HIL | Read-only | HIL REQUIRED |
| CAN-PHY-HIL-005 | Filter | Two nodes | Flood unrelated std/ext/RTR IDs within budget | Unrelated frames not dispatched | HIL | Limit bus load | HIL REQUIRED |
| CAN-PHY-HIL-006 | Error state | Controlled CAN fault tool | Create warning/passive states | Counters/states accurate | HIL | Never short MCU pins | HIL REQUIRED |
| CAN-PHY-HIL-007 | SR-001 | Controlled bus-off, mocked/no load | Force bus-off while lease mocked or safe fixture | Immediate lease invalidation/safe-off/STANDBY | HIL | Maintenance fixture required | HIL REQUIRED |
| CAN-PHY-HIL-008 | FR-007 | Bus-off active | Restore healthy bus | Holdoff then operational; no ownership restore | HIL | Observe 1000 ms policy | HIL REQUIRED |
| CAN-PHY-HIL-009 | Robustness | Marginal bus fixture | Repeated bus-off during holdoff | No traffic until stable; counters bounded | HIL | Current-limited protected setup | HIL REQUIRED |
| CAN-PHY-HIL-010 | Physical layer | Scope and differential probe | Capture dominant/recessive waveform | Levels, timing, ringing, symmetry acceptable | HIL | Proper differential probing | HIL REQUIRED |
| CAN-PHY-HIL-011 | Termination | Power off | Measure CANH-CANL resistance | About 60 ohms with two ends enabled | manual HIL | Power removed | HIL REQUIRED |
| CAN-PHY-HIL-012 | EMC boundary | Final PCB and lab plan | ESD/EFT/surge/emissions tests | Results recorded; no unearned certification claim | certified lab/HIL | Formal test plan required | HARDWARE REQUIRED |

## Execution Rules

- A compile result cannot mark a HIL row PASS.
- Internal loopback does not validate ISO1042, isolated power, CANH/CANL,
  termination, cable, arbitration with another node, or external ACK behavior.
- No normal-mode firmware shall be flashed until a reviewed transceiver path is
  connected or TX is intentionally isolated in a controlled fixture.
- No test may automatically enter RUNNING, clear a real fault, or set nonzero
  PWM on the development target.
