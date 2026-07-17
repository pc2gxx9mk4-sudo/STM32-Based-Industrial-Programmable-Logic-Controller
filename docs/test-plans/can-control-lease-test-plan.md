# CAN Control Lease Test Plan

## Document Control

| Item | Value |
|---|---|
| Module | CAN control lease and protected control commands |
| Protocol version | 1.0 (`0x10`) |
| Target | NUCLEO-F446RE / STM32F446RET6 |
| CAN mode | Internal loopback for executable on-target diagnostics |
| Status | Frozen before implementation changes |
| Date | 2026-07-16 |

## Status Definitions

- `PASS`: executed and actual result matched the expected result.
- `FAIL`: executed and actual result differed.
- `NOT RUN`: not executed yet.
- `BLOCKED`: execution prevented by an external dependency.
- `HIL REQUIRED`: requires controlled hardware-in-the-loop and maintenance
  interlock.
- `HOST UNIT TEST REQUIRED`: requires mocked host dependencies to execute
  without driving real hardware.

## Safety Preconditions

The default on-target suite may run only when:

- The controller is in STANDBY.
- No control lease is active or pending expiration handling.
- Requested and applied PWM are both zero.
- The suite cannot enter RUNNING, clear a real fault, or set nonzero PWM.

Tests that violate these conditions are not part of the automatic target suite.

## Static and Build Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CL-BLD-001 | FR-017 | Repository available | Search all calls to `CanService_TryReceive()` | Only CanDispatcher calls the service API | build/static | Read-only | PASS |
| CL-BLD-002 | Resource requirements | Phase 2 source complete | `git diff --check` | No whitespace errors | build/static | None | PASS |
| CL-BLD-003 | Acceptance 7 | ARM toolchain installed | Clean Debug configure and build with Ninja | Exit 0, no compiler warnings, ELF produced | build | Does not prove runtime safety | PASS |
| CL-BLD-004 | Wire freeze | Source complete | Inspect definitions, implementation, diagnostic | ACQUIRE response is token + LE16 milliseconds | build/static | Read-only | PASS |
| CL-BLD-005 | TR-001 | Source complete | Search runtime modules for `HAL_Delay`, heap APIs, and unbounded waits | No prohibited runtime blocking or heap use | build/static | Read-only | PASS |

## Phase 1 On-Target Diagnostic Matrix

These seven existing cases shall remain in the complete suite.

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CL-P1-001 | FR-018 | Safe diagnostic preconditions | Send valid PING | `OK`, firmware version bytes correct | internal loopback | No state change | PASS |
| CL-P1-002 | FR-018 | Safe diagnostic preconditions | Send valid GET_STATUS | `OK`, known state/fault and reserved flags zero | internal loopback | Read-only | PASS |
| CL-P1-003 | FR-018 | Safe diagnostic preconditions | Send wrong version | `INVALID_VERSION`, response data zero | internal loopback | No state change | PASS |
| CL-P1-004 | FR-018 | Safe diagnostic preconditions | Send DLC 7 request | `INVALID_LENGTH`, deterministic response | internal loopback | No state change | PASS |
| CL-P1-005 | FR-018 | Safe diagnostic preconditions | Send client ID zero | `INVALID_PARAMETER` | internal loopback | No state change | PASS |
| CL-P1-006 | FR-018 | Safe diagnostic preconditions | Send unknown opcode | `UNSUPPORTED_COMMAND` | internal loopback | No state change | PASS |
| CL-P1-007 | FR-018 | Safe diagnostic preconditions | Send nonzero reserved field | `RESERVED_FIELD_NONZERO` | internal loopback | No state change | PASS |

## Phase 2 Safe On-Target Diagnostic Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CL-P2-001 | FR-002 to FR-006 | STANDBY, no lease, PWM zero | Acquire 5000 ms lease | `OK`; nonzero token; bytes 6–7 equal 5000 LE | internal loopback | Does not enter RUNNING | PASS |
| CL-P2-002 | FR-014 | CL-P2-001 complete | Resend byte-identical acquire | Byte-identical cached response; acquire not repeated | internal loopback | Lease remains unchanged | PASS |
| CL-P2-003 | FR-015 | Original acquire cache active | Same client/sequence, changed duration byte | `DUPLICATE_CONFLICT`; original lease preserved | internal loopback | No state change | PASS |
| CL-P2-004 | FR-003 | Primary lease active | Second client requests lease | `CONTROL_BUSY`; primary owner preserved | internal loopback | No state change | PASS |
| CL-P2-005 | FR-007, FR-009 | Primary lease active | KEEPALIVE with incorrect token | `INVALID_SESSION`; no renewal | internal loopback | No state change | PASS |
| CL-P2-006 | FR-007 | Primary lease active | Valid KEEPALIVE | `OK`; same token; LE16 remaining duration valid | internal loopback | No actuator command | PASS |
| CL-P2-007 | FR-008, SR-001 | Primary lease active, PWM zero | Valid RELEASE_CONTROL | `OK`; lease inactive; response data zero; PWM remains zero | internal loopback | No actuator command | PASS |
| CL-P2-008 | FR-007 to FR-009 | Lease released | KEEPALIVE with old credentials | `CONTROL_NOT_OWNED` | internal loopback | No state change | PASS |
| CL-P2-009 | FR-002 to FR-006 | No lease | Acquire with requested duration zero | `OK`; new nonzero token; LE16 effective duration is 1000 | internal loopback | Remain STANDBY | PASS |
| CL-P2-010 | FR-008 | Default lease active | Valid RELEASE_CONTROL | `OK`; lease inactive; response data zero | internal loopback | No actuator command | PASS |
| CL-P2-011 | FR-002 | No lease | Acquire 99 ms lease | `INVALID_PARAMETER`; no lease | internal loopback | No state change | PASS |
| CL-P2-012 | FR-002 | No lease | Acquire 5001 ms lease | `INVALID_PARAMETER`; no lease | internal loopback | No state change | PASS |
| CL-P2-013 | FR-002 to FR-006 | No lease | Acquire 100 ms lease | `OK`; new nonzero token; LE16 duration is 100 | internal loopback | Remain STANDBY | PASS |
| CL-P2-014 | SR-003, SR-004 | Short lease active | Wait beyond lease plus guard, then KEEPALIVE with old token | Lease inactive; event consumed once; `CONTROL_NOT_OWNED`; PWM zero | internal loopback | No nonzero output | PASS |

## Host Unit or Controlled HIL Matrix

These tests shall not be added to the default on-target diagnostic.

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CL-SAFE-001 | SR-001 | Mock PWM at requested/applied nonzero | Call `PwmControl_ForceSafeOff()` | requested=0, applied=0, compare=0 in same call | host unit | Mock timer only | HOST UNIT TEST REQUIRED |
| CL-SAFE-002 | SR-002 | RUNNING with nonzero mocked PWM | Submit STOP event | Safe-off occurs before/with transition; final STANDBY | host unit / HIL | HIL requires disconnected load | HOST UNIT TEST REQUIRED |
| CL-SAFE-003 | SR-002 | Any state with nonzero mocked target | Activate critical fault | target/applied/compare become zero; state FAULT | host unit / HIL | Do not inject fault while driving a load | HOST UNIT TEST REQUIRED |
| CL-SAFE-004 | SR-002 to SR-004 | RUNNING with active lease and nonzero mocked PWM | Advance tick beyond lease; process protocol | Immediate safe off, STANDBY, one timeout count, inactive lease | host unit / HIL | HIL requires maintenance interlock | HOST UNIT TEST REQUIRED |
| CL-SAFE-005 | FR-016 | Response queue full in mock | Submit state-changing request | Command not executed; queue/internal failure counted | host unit | No hardware | HOST UNIT TEST REQUIRED |
| CL-CMD-001 | FR-009, FR-010 | STANDBY, safe input inactive, no fault, valid owner | RUN request | `OK`, transition to RUNNING | host unit / HIL | Default target diagnostic prohibited | HIL REQUIRED |
| CL-CMD-002 | FR-010 | STANDBY, safety input active, valid owner | RUN request | Rejected; remain STANDBY or FAULT; no output | host unit / HIL | Interlock must not be bypassed | HIL REQUIRED |
| CL-CMD-003 | FR-010 | STANDBY, no fault, analog filter initializing | RUN request | Analog initialization alone does not reject RUN | host unit | Confirms documented scope | HOST UNIT TEST REQUIRED |
| CL-CMD-004 | FR-010 | STANDBY, active analog fault | RUN request | `ACTIVE_FAULT`; no transition | host unit / HIL | Do not manipulate unsafe analog voltage without fixture | HOST UNIT TEST REQUIRED |
| CL-CMD-005 | FR-012, SR-006 | Clearable mocked fault, valid owner | CLEAR_FAULT | `OK`, resulting STANDBY/NONE response | host unit | Mock physical condition | HOST UNIT TEST REQUIRED |
| CL-CMD-006 | FR-012, SR-006 | Safety fault with interlock still active | CLEAR_FAULT | Rejected; fault remains active | host unit / HIL | Do not bypass interlock | HOST UNIT TEST REQUIRED |
| CL-CMD-007 | FR-013 | Valid owner, PWM mock ready | SET_PWM_DUTY 0 | response byte5=0, byte6=0, byte7=current applied | host unit | Zero target only is safe on target but not in auto suite | HOST UNIT TEST REQUIRED |
| CL-CMD-008 | FR-013 | Controlled HIL, RUNNING, valid owner | SET_PWM_DUTY nonzero | response layout correct; ramp behavior preserved | HIL | Disconnected/controlled load and maintenance interlock | HIL REQUIRED |
| CL-CMD-009 | FR-013 | Valid owner | SET_PWM_DUTY 101 | `INVALID_PARAMETER`; target unchanged | host unit | No output | HOST UNIT TEST REQUIRED |
| CL-DUP-001 | FR-014 | Mock command execution counter | Duplicate RUN request | Transition handler executes once; response replayed | host unit | No real actuator | HOST UNIT TEST REQUIRED |
| CL-DUP-002 | FR-015, TR-002 | Cache timestamp near tick wrap | Advance wrapped tick beyond interval, reuse sequence | Request treated as new after expiry | host unit | No hardware | HOST UNIT TEST REQUIRED |
| CL-TIME-001 | TR-002 | Lease refresh tick near wrap | Advance wrapped tick below/at duration | Active before duration; expires at duration | host unit | No hardware | HOST UNIT TEST REQUIRED |

## Hardware Execution Procedure

1. Confirm the intended NUCLEO-F446RE through USB/ST-LINK identification.
2. Clean-build the exact working tree under test.
3. Flash and verify the ELF with OpenOCD.
4. Open the ST-LINK VCP at 115200 baud.
5. Save startup output, including CAN protocol and dispatcher readiness.
6. Run raw loopback command `k` and save the result.
7. Confirm STANDBY and zero requested/applied PWM.
8. Run protocol diagnostic command `g` and save the complete result.
9. Confirm the reported count equals the frozen total and the suite passes.
10. Recheck state, fault, and PWM status after the suite.

## Expected UART Summary

```text
CAN: READY mode=LOOPBACK bitrate=500k
CAN_PROTOCOL: READY
CAN_DISPATCHER: READY
CAN_TEST: PASS ...
CAN_PROTOCOL_TEST: STARTED tests=21
CAN_PROTOCOL_TEST: PASS tests=21/21 ...
```

Exact durations are measured values and are not frozen strings.

## Latest Execution

Executed on 2026-07-16 from commit `750fe56` on the identified
NUCLEO-F446RE. The clean build, flash verification, raw loopback, and complete
21-case protocol diagnostic passed. The protocol suite completed in 164 ms.
Pre-test and post-test checks both reported STANDBY, no active fault, requested
PWM 0%, applied PWM 0%, and timer compare zero.

Detailed commands and raw output are retained in
`docs/test-results/can-control-lease-2026-07-16.md`.

## External CAN Limitations

The internal-loopback results do not test transceiver pins, CANH/CANL,
termination, arbitration, a second node, bus errors, recovery, cabling, or EMC.
Those cases remain `HARDWARE REQUIRED` for a later milestone.
