# CAN Telemetry Test Plan

## Document Control

| Item | Value |
|---|---|
| Module | CAN telemetry and diagnostic queries |
| Protocol | 1.0 (`0x10`) |
| Branch | `feature/can-telemetry` |
| Status | Frozen before implementation |
| Date | 2026-07-17 |

## Safety Boundary

The default target procedure observes naturally scheduled telemetry in CAN1
internal loopback. It shall not enter RUNNING, clear a fault, acquire control,
or set nonzero PWM. Fault injection, bus-off behavior, nonzero output, and
physical error-state tests are host-unit or controlled-HIL cases.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-TEL-BLD-001 | All | Telemetry implementation complete | `git diff --check` | No whitespace errors | build | None | PASS |
| CAN-TEL-BLD-002 | All | ARM toolchain available | Clean configure and build | ELF links; no warnings | build | No target | PASS |
| CAN-TEL-BLD-003 | FR-015 | Source tree available | Search for `CanService_TryReceive` | Dispatcher is sole application caller | static inspection | None | PASS |
| CAN-TEL-BLD-004 | FR-016 | Wire definitions available | Review constants and static assertions | IDs, length, page bounds, and periods agree | static inspection | None | PASS |
| CAN-TEL-BLD-005 | TR-001, TR-002 | Source tree available | Search telemetry runtime for heap, `HAL_Delay`, receive calls | No forbidden path | static inspection | None | PASS |

## Host Unit Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-TEL-HOST-001 | FR-001 | Dependencies mocked not ready | Initialize telemetry | false; no send; no state/output call | host unit | No hardware | PASS |
| CAN-TEL-HOST-002 | FR-001, FR-002 | Dependencies ready, tick 0 | Initialize and process before 100 ms | Ready; no immediate frame | host unit | No hardware | PASS |
| CAN-TEL-HOST-003 | FR-002, FR-003, FR-006 | Known snapshots | Advance to 100 ms | One 0x241 frame; exact payload; status counter advances | host unit | No hardware | PASS |
| CAN-TEL-HOST-004 | FR-003 | Active lease with 1, 10, 2541, 5000 ms remaining | Build due status frames | Lease units encode 1, 1, 255, 255 | host unit | No hardware | PASS |
| CAN-TEL-HOST-005 | FR-004, FR-006 | Valid normal analog snapshot | Advance to analog due time | Exact 0x261 LE payload and flags | host unit | No hardware | PASS |
| CAN-TEL-HOST-006 | FR-004 | Initializing, under, and over snapshots | Build analog frames | NOT_VALID/UNDER/OVER and flags agree | host unit | No hardware | PASS |
| CAN-TEL-HOST-007 | FR-004, FR-010 | Voltage above 16-bit mock limit | Build/query analog | Voltage saturates at 65535 | host unit | No hardware | PASS |
| CAN-TEL-HOST-008 | FR-005 | Known protocol/service counters and flags | Advance to diagnostic due time | Exact 0x2A1 payload with saturation | host unit | No hardware | PASS |
| CAN-TEL-HOST-009 | FR-006 | Successful frame counter at 255 | Send next frame | Payload contains 255; next state wraps to 0 | host unit | No hardware | PASS |
| CAN-TEL-HOST-010 | FR-014, TR-001 | Protocol response pending | Make telemetry due and process | No telemetry send attempted | host unit | No hardware | PASS |
| CAN-TEL-HOST-011 | FR-014 | Raw/protocol diagnostic pending | Make telemetry due and process | Transmission paused; no catch-up burst | host unit | No hardware | PASS |
| CAN-TEL-HOST-012 | FR-002, TR-002 | Scheduler tick near wrap | Advance through `UINT32_MAX` | Frames become due at wrapped elapsed period | host unit | No hardware | PASS |
| CAN-TEL-HOST-013 | FR-002, FR-006 | Status/analog/diagnostic simultaneously due | Process repeatedly | At most one send attempt per call, priority order | host unit | No hardware | PASS |
| CAN-TEL-HOST-014 | FR-007, FR-008 | Baseline history captured | Add activation then clear record | Ordered exact 0x281 event payloads | host unit | No hardware | PASS |
| CAN-TEL-HOST-015 | FR-007 | History contains records before init | Initialize telemetry | Existing records not replayed | host unit | No hardware | PASS |
| CAN-TEL-HOST-016 | FR-007, FR-008 | Timeout counter advances | Process telemetry | Communication-timeout event queued and sent | host unit | No hardware | PASS |
| CAN-TEL-HOST-017 | FR-007, SR-003 | CAN bus-off entry advances with lease active | Process protocol and telemetry | Immediate safe off/invalidation plus best-effort event | host unit | Mock output only | PASS |
| CAN-TEL-HOST-018 | FR-007 | Reset cause is IWDG | Initialize and process | One watchdog-reset event; no state/output change | host unit | No hardware | PASS |
| CAN-TEL-HOST-019 | FR-009 | Event send fails twice then succeeds | Advance retry intervals | Two bounded failures; third success; no drop | host unit | No hardware | PASS |
| CAN-TEL-HOST-020 | FR-009 | Event send always fails | Advance three attempts | Head dropped; drop counter increments; processing continues | host unit | No hardware | PASS |
| CAN-TEL-HOST-021 | FR-009 | Event queue full | Add another event | No overflow; drop evidence retained | host unit | No hardware | PASS |
| CAN-TEL-HOST-022 | FR-015 | Valid loopback frames for all four IDs | Route through handler | Claimed; per-type receive count and last data updated | host unit | No hardware | PASS |
| CAN-TEL-HOST-023 | FR-015 | Assigned ID with wrong DLC/version | Route through handler | Claimed and malformed count increments; no state call | host unit | No hardware | PASS |
| CAN-TEL-HOST-024 | FR-015 | Unassigned ID | Route through handler | Returns false | host unit | No hardware | PASS |
| CAN-TEL-HOST-025 | FR-013, TR-004 | Mock ESR and transport outcomes | Send/receive/snapshot | Live fields and saturating counters correct | host unit | No hardware | PASS |
| CAN-TEL-HOST-026 | FR-010 | Valid GET_ANALOG request | Dispatch request | `OK`; exact voltage/quality bytes | host unit | No hardware | PASS |
| CAN-TEL-HOST-027 | FR-011 | Pages 0 through 13 | Dispatch one request per page | Page echoed; exact LE16 or REC/TEC payload | host unit | No hardware | PASS |
| CAN-TEL-HOST-028 | FR-011 | Page 14 | Dispatch GET_DIAGNOSTICS | `INVALID_PARAMETER`; no state change | host unit | No hardware | PASS |
| CAN-TEL-HOST-029 | FR-012 | First valid telemetry query | Dispatch | Accepted | host unit | No hardware | PASS |
| CAN-TEL-HOST-030 | FR-012 | Previous accepted query inside interval | Dispatch new sequence | `RATE_LIMITED` | host unit | No hardware | PASS |
| CAN-TEL-HOST-031 | FR-012 | Previous accepted query at interval boundary | Dispatch | Accepted | host unit | No hardware | PASS |
| CAN-TEL-HOST-032 | FR-012 | Limiter tick near wrap | Dispatch after wrapped interval | Accepted at correct elapsed time | host unit | No hardware | PASS |
| CAN-TEL-HOST-033 | FR-012 | Identical duplicate query inside interval | Replay request | Byte-identical cached response; limiter not re-executed | host unit | No hardware | PASS |

## Firmware Regression Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-TEL-REG-001 | SR-001 | Host PWM suite configured | Run CTest | Existing PWM 8 groups/317 assertions pass | host unit | Mock timer | PASS |
| CAN-TEL-REG-002 | FR-015 | Identified board in safe state | UART `k` | Raw loopback passes | internal loopback | No output change | PASS |
| CAN-TEL-REG-003 | FR-014, SR-001 | Identified board STANDBY, PWM all zero | UART `g` | Complete 25-case Phase 1/2/3 safe protocol suite passes | internal loopback | Suite must remain non-driving | PASS |
| CAN-TEL-REG-004 | SR-001 | Before and after target diagnostics | UART `p`, `d`, `v` | STANDBY/no fault/all requested/applied zero | manual | Do not issue RUN or nonzero duty | PASS |

## Target Internal-Loopback Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-TEL-TGT-001 | FR-001 | Correct NUCLEO identified and flashed | Reset and capture startup | CAN protocol, telemetry, dispatcher READY | internal loopback | Outputs remain safe | PASS |
| CAN-TEL-TGT-002 | FR-002 to FR-006, FR-015 | Firmware idle for at least 1.2 s | UART `t` | Status, analog, diagnostic receive counts advance; malformed zero | internal loopback | Read-only command | PASS |
| CAN-TEL-TGT-003 | FR-002 | Two snapshots separated by known interval | UART `t`, wait, `t` | Counts increase near 10/2/1 frames per second | internal loopback | Read-only command | PASS |
| CAN-TEL-TGT-004 | FR-003, FR-004 | STANDBY, no lease, PWM zero | Inspect last loopback payload via UART | State/fault/PWM/lease and analog bytes agree with UART state | internal loopback | No output change | PASS |
| CAN-TEL-TGT-005 | FR-014 | Telemetry active | Run UART `k` and `g` | Diagnostics pass despite background telemetry pause/resume | internal loopback | No actuator command | PASS |

## Controlled HIL / External CAN Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| CAN-TEL-HIL-001 | TR-003 | External transceiver and second node | Capture periodic traffic for 10 s | IDs, periods, DLC, payloads, and load budget agree | HIL | Proper termination required | HARDWARE REQUIRED |
| CAN-TEL-HIL-002 | SR-003 | Controlled bus, active lease, isolated outputs | Force bus off | Immediate output safe off; ownership lost; no auto-resume | HIL | Maintenance interlock and disconnected load | HIL REQUIRED |
| CAN-TEL-HIL-003 | FR-009 | Controlled fault fixture | Activate and clear physical fault | Ordered event frames match local history | HIL | Do not bypass protection | HIL REQUIRED |
| CAN-TEL-HIL-004 | FR-013 | External CAN error injection | Enter warning/passive/bus-off | REC/TEC and entry counters observable | HIL | Dedicated CAN fault-injection fixture | HARDWARE REQUIRED |

## Target Procedure

1. Confirm the intended NUCLEO-F446RE through ST-LINK USB identification.
2. Clean-build the exact working tree and save size output.
3. Flash and verify the ELF with OpenOCD.
4. Open ST-LINK VCP at 115200 baud and save startup text.
5. Confirm STANDBY, no active fault, and all PWM channels at zero.
6. Wait at least 1.2 seconds and issue read-only UART command `t` twice.
7. Run raw loopback `k` and the complete safe protocol diagnostic `g`.
8. Recheck state, fault, PWM, and telemetry snapshot.
9. Save raw UART output in `docs/test-results/`.

## Evidence Rules

- Build success is not evidence of timing, payload, or safety behavior.
- Internal loopback is not evidence of CANH/CANL electrical behavior.
- A target PASS requires saved actual UART output, not reconstructed expected
  text.
- Tests not run remain `NOT RUN`, `HOST UNIT TEST REQUIRED`, `HIL REQUIRED`, or
  `HARDWARE REQUIRED`.

## Latest Execution

On 2026-07-17, commit `f2ab557` plus documentation-only working-tree updates
passed `git diff --check`, a clean warning-free ARM GCC build, and four host
executables totaling 655 assertions with zero failures. The identified target
reported device ID `0x421`, 512 KiB flash, and approximately 3.24 V; OpenOCD
programming and verification passed.

UART/internal-loopback verification subsequently passed. Startup reported all
CAN modules ready, an automated two-snapshot observation produced deltas of
23 status, 4 analog, and 2 diagnostic frames over the two-second interval plus
the two 250 ms serial collection windows, and all malformed/error counters
remained zero. Raw loopback passed in 2 ms and the safe protocol suite passed
25/25 cases in 168 ms. The controller remained STANDBY with no fault and all
four PWM channels at zero immediately after the suite. Detailed commands and
actual output are recorded in
`docs/test-results/can-telemetry-2026-07-17.md`.
