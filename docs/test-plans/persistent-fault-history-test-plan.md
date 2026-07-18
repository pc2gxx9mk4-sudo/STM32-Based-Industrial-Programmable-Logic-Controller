# Persistent Fault History Test Plan

## Document Status

Status: FROZEN BEFORE IMPLEMENTATION

Host fault injection proves media bytes, recovery, queueing, and failure
isolation. It does not prove a physical F-RAM, retention, power ramp, or final
PCB signal integrity; those cases remain HIL REQUIRED.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| PFH-BLD-001 | All | Changes complete | `git diff --check` | No whitespace errors | build | None | NOT RUN |
| PFH-BLD-002 | All | ARM toolchain | Clean configure/build | Warning-free ELF and bounded memory | build | No target | NOT RUN |
| PFH-BLD-003 | FR-004/005 | Source | Inspect constants/static asserts | Exact range, 32-byte slots, 896 slots | static | None | NOT RUN |
| PFH-BLD-004 | SR-001/005 | Source | Inspect `FaultHistory_RecordEvent()` | Queue copy only; no media/HAL/delay/retry | static | Safety path | NOT RUN |
| PFH-BLD-005 | SR-002 | `main.c` | Inspect process order | Output/PWM processing precedes journal process | static | Fail-safe order | NOT RUN |
| PFH-BLD-006 | Architecture | Source search | Search F-RAM/SPI callers and heap/delay | Existing ownership preserved; none forbidden | static | None | NOT RUN |
| PFH-BLD-007 | Existing CAN | Source search | Search `CanService_TryReceive()` | Dispatcher remains sole application caller | static | None | NOT RUN |
| PFH-BLD-008 | FR-005/006 | Source | Inspect every media field mapping | Explicit LE and mapping; no struct write | static | None | NOT RUN |

## RAM Integration Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| PFH-RAM-001 | FR-001 | Empty ring | Init/get invalid and empty indices | Existing behavior preserved | host unit | No media | NOT RUN |
| PFH-RAM-002 | FR-001/002 | Queue spy | Record activation/clear | Exact RAM record then exact notification | host unit | Fake persistence | NOT RUN |
| PFH-RAM-003 | SR-001 | Queue rejects | Record valid event | RAM returns success and retains record | host unit | Proves isolation | NOT RUN |
| PFH-RAM-004 | FR-001 | More than 16 events | Read oldest-to-newest | Ring overwrites oldest; sequence continues | host unit | No media | NOT RUN |
| PFH-RAM-005 | SR-003 | Populated ring | Clear | RAM empty; no persistence erase/queue call | host unit | No media mutation | NOT RUN |
| PFH-RAM-006 | FR-001/006 | Invalid fault/event | Record | Rejected; no RAM or queue mutation | host unit | None | NOT RUN |
| PFH-RAM-007 | FR-018 | Sequence near wrap | Record | Documented RAM sequence wrap, no bounds issue | host unit/static | None | NOT RUN |

## Journal Recovery Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| PFH-REC-001 | FR-017 | F-RAM not ready | Initialize | Not ready; zero read/write | host unit | Fake media | NOT RUN |
| PFH-REC-002 | FR-008/010 | Empty 0xFF media | Initialize | Ready; 112 reads; next slot 0/seq 1/session 1 | host unit | Read-only | NOT RUN |
| PFH-REC-003 | FR-005/006/007 | One exact record | Initialize | Exact fields/newest/count recovered | host unit | Read-only | NOT RUN |
| PFH-REC-004 | FR-007/008 | Valid marker | Corrupt each fixed field/reserved/semantic/CRC | Slot rejected and exact counter increments | host unit | Read-only | NOT RUN |
| PFH-REC-005 | FR-007/014 | Zero/partial/wrong marker | Initialize | Slot uncommitted; never newest | host unit | Read-only | NOT RUN |
| PFH-REC-006 | FR-009 | Ordered records across slot wrap | Initialize | Strict newest selected; next physical slot correct | host unit | Read-only | NOT RUN |
| PFH-REC-007 | FR-009/010 | Sequences across uint32 wrap | Initialize | Modulo ordering and next zero sequence correct | host unit | Read-only | NOT RUN |
| PFH-REC-008 | FR-009 | Equal sequence in two valid slots | Initialize | Conflict; appends disabled; no write | host unit | Preserve evidence | NOT RUN |
| PFH-REC-009 | FR-009 | Exact half-range separation | Initialize | Conflict; appends disabled | host unit | Preserve evidence | NOT RUN |
| PFH-REC-010 | FR-009 | Non-transitive valid set | Initialize | Conflict detected by second-pass proof | host unit | Preserve evidence | NOT RUN |
| PFH-REC-011 | FR-008 | Fail each scan chunk | Initialize | Not ready; I/O failure; no write | host fault injection | Fake media | NOT RUN |
| PFH-REC-012 | FR-003 | Existing RAM records | Initialize | Records queued oldest-first; no append in init | host integration | Fake RAM/media | NOT RUN |
| PFH-REC-013 | FR-010 | Newest session UINT32_MAX | Initialize | Current event-bearing session becomes 1 | host unit | None | NOT RUN |

## Queue and Append Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| PFH-APP-001 | FR-006/011 | Ready empty journal | Queue valid/invalid/null records | Exact acceptance/rejection; FIFO unchanged on invalid | host unit | No write until process | NOT RUN |
| PFH-APP-002 | FR-011 | Queue full | Queue 17th event | Drop counted; original 16 retained | host unit | RAM independent | NOT RUN |
| PFH-APP-003 | FR-012 | One queued event | Call process by phase | At most one media operation per call | host unit | Bounded | NOT RUN |
| PFH-APP-004 | FR-005/007/012 | One queued event | Complete append | Exact bytes, CRC, invalid marker first, valid marker last | host unit | Fake media | NOT RUN |
| PFH-APP-005 | FR-012 | Two queued events | Complete both | FIFO order, sequences/slots advance exactly | host unit | Fake media | NOT RUN |
| PFH-APP-006 | FR-004 | Append through slot 895 | Next event | Wrap to slot zero without range overflow | host unit | Fake media | NOT RUN |
| PFH-APP-007 | FR-012/013 | Fail each write/read phase | Process | One terminal drop; exact counter; slot/sequence advance | host fault injection | No retry | NOT RUN |
| PFH-APP-008 | FR-012/014 | Corrupt uncommitted readback | Process | Commit never written; event terminally dropped | host fault injection | Fake media | NOT RUN |
| PFH-APP-009 | FR-012/014 | Commit succeeds, final read fails | Reinitialize | Runtime marks failure; reboot recovers committed record | host fault injection | Fake media | NOT RUN |
| PFH-APP-010 | FR-007/014 | Cut power after every written byte/phase | Reinitialize | Partial record ignored; complete commit recovered | host power-cut model | Fake media | NOT RUN |
| PFH-APP-011 | FR-013 | Ambiguous failure then later event | Complete later append | No duplicate persistent sequence | host unit | None | NOT RUN |
| PFH-APP-012 | FR-015 | Known state | Snapshot/newest/null getters | Exact copies; no media operation | host unit | Read-only | NOT RUN |
| PFH-APP-013 | FR-018 | Low counter maximum | Repeat outcomes | Every diagnostic counter saturates | host unit/static | None | NOT RUN |
| PFH-APP-014 | Tick behavior | Timestamps near wrap | Queue/append/recover | Exact uint32 uptime preserved | host unit | None | NOT RUN |

## Regression and Current-Board Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| PFH-REG-001 | Existing modules | Host build | Complete CTest | All old/new executables pass | host unit | None | NOT RUN |
| PFH-REG-002 | FR-017 | Identified board, no F-RAM | Flash/boot | Journal NOT READY; firmware responsive; zero writes | target | Outputs zero | NOT RUN |
| PFH-REG-003 | FR-015/016 | Target booted | UART `j` | Cached not-ready summary; no SPI transaction/write | manual target | Read-only | NOT RUN |
| PFH-REG-004 | SR-001/002 | Real analog fault allowed to occur | Inspect `p`,`d`,`h`,`j`,`o`,`v` | Fault active, RAM event present, journal unavailable, outputs zero | manual target | Do not clear real fault | NOT RUN |
| PFH-REG-005 | Existing CAN | Safe target | UART `k`; run `g` only with valid interlocks | Raw regression passes; protocol passes or honestly blocked | loopback | No RUN/output | NOT RUN |
| PFH-REG-006 | Existing Modbus | Target booted | UART `m` | Read-only server remains RX-safe | manual target | Read-only | NOT RUN |

## Physical F-RAM HIL Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| PFH-HIL-001 | FR-008 | Fitted selected F-RAM | Boot scan | Ready; bounded scan; no boot write | HIL | Outputs disabled | HIL REQUIRED |
| PFH-HIL-002 | FR-007/012 | Logic analyzer | Create controlled diagnostic fault/clear | Exact marker-last SPI sequence | HIL | Maintenance interlock | HIL REQUIRED |
| PFH-HIL-003 | FR-014 | Controlled power switch | Cut power at every append phase | Only complete commit recovered | power-cycle HIL | Current-limited, no loads | HIL REQUIRED |
| PFH-HIL-004 | FR-004/009 | Fill/wrap fixture | Append more than 896 controlled records | Correct ring wrap and newest recovery | HIL | Test image, no actuators | HIL REQUIRED |
| PFH-HIL-005 | Data retention | Known journal | Power-off dwell and reboot | Records retained within approved interval | HIL | No destructive field data | HIL REQUIRED |
| PFH-HIL-006 | Performance | Fitted media | Measure startup scan and append phases | Meets reviewed loop/watchdog budget | scope/trace HIL | No loads | HIL REQUIRED |
| PFH-HIL-007 | Signal/power integrity | Final PCB | Worst-case captures and brownout/ramp | Valid levels/timing; no false commit | controlled HIL | Current limit | HARDWARE REQUIRED |

## Execution Rules

- Normal target diagnostics never erase or intentionally write journal test
  patterns.
- Real fault/interlock conditions are not cleared for this diagnostic.
- Host power-cut testing must preserve the exact byte prefix written before
  each modeled interruption.
- An absent F-RAM is a not-ready regression result, not physical-media PASS.
- Failed append tests never weaken queue, CRC, semantic, or commit checks.
