# RS-485 / Modbus RTU Test Plan

## Document Status

Status: FROZEN BEFORE IMPLEMENTATION

Host tests can prove framing, CRC, map, state machines, and failure behavior.
External RS-485 electrical behavior remains HIL REQUIRED.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| MB-BLD-001 | All | Changes complete | `git diff --check` | No whitespace errors | build | None | NOT RUN |
| MB-BLD-002 | All | ARM toolchain | Clean configure/build | Warning-free ELF | build | No target | NOT RUN |
| MB-BLD-003 | HR-001/002 | Generated diff | Inspect `.ioc`, USART, TIM, GPIO, IRQ | Exact approved profile only | static | DE Low | NOT RUN |
| MB-BLD-004 | Timing/resources | Source | Search heap, delay, busy wait | None present | static | None | NOT RUN |
| MB-BLD-005 | Architecture | Source | Inspect includes/callers | Core has no HAL/application dependency | static | None | NOT RUN |
| MB-BLD-006 | Existing CAN | Source | Search receive ownership | Dispatcher remains sole CAN RX owner | static | None | NOT RUN |

## CRC and Core Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| MB-CORE-001 | FR-001/005 | Invalid configs | Null, bad unit/timing/callbacks | Init rejected | host unit | None | NOT RUN |
| MB-CORE-002 | FR-004 | Known Modbus vectors | Compute CRC | Exact standard CRC | host unit | None | NOT RUN |
| MB-CORE-003 | FR-005 | Empty server | Bytes within t1.5, process before t3.5 | Frame remains pending | host unit | None | NOT RUN |
| MB-CORE-004 | FR-005 | Complete frame | Reach exact t3.5 | Frame completes once | host unit | None | NOT RUN |
| MB-CORE-005 | FR-006 | Partial frame | Gap >t1.5 and <t3.5 | Discard until silence | host unit | None | NOT RUN |
| MB-CORE-006 | FR-006 | Discard state | Byte before/after exact t3.5 | Ignore then restart correctly | host unit | None | NOT RUN |
| MB-CORE-007 | Timing | TIM near wrap | Frame/gaps cross wrap | Correct behavior | host unit | None | NOT RUN |
| MB-CORE-008 | FR-003 | 256-byte capacity | 256 then 257 bytes | Bound respected; overflow counted | host unit | None | NOT RUN |
| MB-CORE-009 | FR-004 | Bad CRC | Addressed request | No callback/response | host unit | None | NOT RUN |
| MB-CORE-010 | FR-007 | Foreign address | Valid request | Ignored/counted | host unit | None | NOT RUN |
| MB-CORE-011 | FR-001/007 | Broadcast | Valid read/bad function | No response/state change | host unit | None | NOT RUN |
| MB-CORE-012 | FR-008 | FC03 request | Quantities 1 and 125 | Correct byte count/data/CRC | host unit | Read-only | NOT RUN |
| MB-CORE-013 | FR-008 | FC04 request | Valid range | Correct response | host unit | Read-only | NOT RUN |
| MB-CORE-014 | FR-009 | Addressed request | Unsupported function | Exception 0x01 | host unit | None | NOT RUN |
| MB-CORE-015 | FR-009 | FC03/04 | Undefined/crossing range | Exception 0x02 | host unit | None | NOT RUN |
| MB-CORE-016 | FR-008/009 | FC03/04 | Qty 0, 126, malformed length | Exception 0x03 | host unit | None | NOT RUN |
| MB-CORE-017 | FR-009 | Provider failure | Valid request | Exception 0x04 | host unit | None | NOT RUN |
| MB-CORE-018 | FR-012 | Pending response | Small output capacity/service busy | Response retained | host unit | None | NOT RUN |
| MB-CORE-019 | FR-013 | Response pending | Second request | Rejected/count; first unchanged | host unit | None | NOT RUN |
| MB-CORE-020 | FR-014 | Low counter max | Repeat all event types | Counters saturate | host unit | None | NOT RUN |

## Register Map Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| MB-MAP-001 | FR-015 | Config map | Read each 0x0000–0x0008 | Exact frozen constants | host unit | Read-only | NOT RUN |
| MB-MAP-002 | FR-010 | Known snapshots | Read live range | Exact big-endian registers | host unit | Read-only | NOT RUN |
| MB-MAP-003 | FR-010 | Every system state | Read state | Stable explicit codes | host unit | None | NOT RUN |
| MB-MAP-004 | FR-010 | Every fault | Read fault | Stable explicit codes | host unit | None | NOT RUN |
| MB-MAP-005 | FR-010 | Init/stale/ranges | Read analog state | Exact stable codes | host unit | None | NOT RUN |
| MB-MAP-006 | FR-015 | Defined gaps | Crossing/unknown ranges | Illegal address, no partial output | host unit | None | NOT RUN |
| MB-MAP-007 | SR-005 | Sentinel app state | Perform every read/error | No state/output mutation | host unit | None | NOT RUN |

## Physical Service Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| MB-SVC-001 | SR-001 | Fake HAL | Initialize | DE Low before RX arm | host integration | Fake GPIO | NOT RUN |
| MB-SVC-002 | SR-002 | RX callback | One/foreign UART callbacks | Only USART3 event queued/rearmed | host integration | Fake ISR | NOT RUN |
| MB-SVC-003 | SR-002/004 | Fill RX ring | One extra byte | No overwrite; overflow published | host integration | None | NOT RUN |
| MB-SVC-004 | SR-003 | Queue TX | Process at 4/5 us | Start only at exact setup | host integration | Fake GPIO | NOT RUN |
| MB-SVC-005 | SR-003 | TX active | TC callback | DE Low immediately | host integration | Fake ISR | NOT RUN |
| MB-SVC-006 | SR-004 | TX start rejected | Process | DE Low; failure counted | host integration | None | NOT RUN |
| MB-SVC-007 | SR-004 | UART error | Callback in RX/TX | DE Low; recovery scheduled | host integration | None | NOT RUN |
| MB-SVC-008 | FR-012 | TX busy/capacity | Queue requests | Reject without overwrite | host integration | None | NOT RUN |
| MB-SVC-009 | Timing | TIM wrap | DE setup across wrap | Correct transition | host integration | None | NOT RUN |
| MB-SVC-010 | Diagnostics | Low counter max | Repeat errors | Counters saturate | host integration | None | NOT RUN |

## Application Bridge Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| MB-APP-001 | Interfaces | Service init success/failure | Initialize bridge | Exact ready/failure state; failed service not used | host integration | DE policy owned by service | NOT RUN |
| MB-APP-002 | FR-004/008/010 | Valid FC03 byte events | Process after t3.5 | Exact response reaches physical queue | host integration | Read-only | NOT RUN |
| MB-APP-003 | FR-012 | Physical queue busy | Process repeatedly | Core retains response until complete copy accepted | host integration | None | NOT RUN |
| MB-APP-004 | FR-003/SR-004 | Older events plus overflow latch | Process | Older events drain first, then core enters discard path | host integration | No partial frame executes | NOT RUN |

## Regression and Target Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| MB-REG-001 | Existing modules | Host build | Complete CTest | All old/new tests pass | host unit | None | NOT RUN |
| MB-REG-002 | CubeMX | Identified target | Flash/boot | Existing modules and Modbus ready | target | Outputs zero | NOT RUN |
| MB-REG-003 | Diagnostics | Target booted | UART `m` | DE Low, coherent counters | manual target | Read-only | NOT RUN |
| MB-REG-004 | Existing CAN | Safe state | UART `k`, reset, `g` | Existing suites pass | loopback | No RUN/output | NOT RUN |
| MB-REG-005 | SR-006 | Before/after | UART `p`,`d`,`o`,`v` | STANDBY and outputs zero | manual target | Read-only | NOT RUN |

## External HIL Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| MB-HIL-001 | HR-003/SR-001 | Transceiver fitted | Reset/power cycle | Driver remains disabled | scope HIL | No bus load | HIL REQUIRED |
| MB-HIL-002 | FR-002/005 | Second node | Valid 38400 8E1 requests | Interoperable responses | HIL | Isolated bus | HIL REQUIRED |
| MB-HIL-003 | SR-003 | Logic analyzer | Measure DE vs first/last bit | Setup/hold pass, no collision | scope HIL | Two-node bus | HIL REQUIRED |
| MB-HIL-004 | HR-006 | Cable ends | Termination combinations | Only correct end termination passes | HIL | Current limited | HIL REQUIRED |
| MB-HIL-005 | HR-006 | Multi-node bus | Bias placement/open idle | Stable idle/failsafe | HIL | One bias point | HIL REQUIRED |
| MB-HIL-006 | Error handling | Active traffic | Disconnect/short/noise | No unsafe state; recovery observed | controlled HIL | Protected source | HIL REQUIRED |
| MB-HIL-007 | HR-004 | Isolation fixture | Ground offset/common mode | Approved boundary holds | certified HIL | High voltage | HARDWARE REQUIRED |
| MB-HIL-008 | HR-005 | Final PCB | ESD/EFT/surge | Recorded against test level | certified lab | Formal procedure | HARDWARE REQUIRED |
| MB-HIL-009 | Signal integrity | Max cable/node plan | Eye/waveform capture | Margin meets approved limits | scope HIL | Terminated bus | HIL REQUIRED |

## Execution Rules

- No target diagnostic sends a write request or actuates an output.
- Host tests do not establish RS-485 electrical compliance.
- Inventory is rechecked before schematic approval and procurement.
- Failed HIL never triggers automatic fault clear or RUN.
