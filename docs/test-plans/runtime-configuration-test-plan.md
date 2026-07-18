# Runtime Configuration Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| RCF-T001 | 001–003 | Reviewed defaults/policy | Initialize with no media, optional | Ready degraded defaults; exact values | Host unit | No hardware |
| RCF-T002 | 002–003 | Valid values | Serialize | Exact 84 bytes at every frozen offset; reserved zero | Host unit | Buffer only |
| RCF-T003 | 002–008 | Serialized record available | Load | Atomic persistent values, source/result exact | Host unit | Faked load |
| RCF-T004 | 008 | Recovered record | Load RECOVERED | Same values, recovered source/result/counter | Host unit | Faked load |
| RCF-T005 | 009 | Optional policy | Inject every non-success load result | Complete defaults, degraded result mapping, no partial value | Host unit | No media write |
| RCF-T006 | 010–011 | Required policy | Inject every load/parse/validation failure | Not ready; safe diagnostic defaults retained | Host unit | RUN not modeled |
| RCF-T007 | 002 | Valid base payload | Corrupt magic/version/length/flags/reserved/trailing unused bytes | Invalid payload, no partial apply | Host unit | Table-driven |
| RCF-T008 | 004–007 | Valid base payload | Test below/at/above every address, period, count, unit, ADC, gain, offset, threshold, timing bound | Exact boundary acceptance/rejection | Host unit | Table-driven |
| RCF-T009 | 007 | One-channel policy | Nonzero unused channel record | Reject payload | Host unit | Prevent stale settings |
| RCF-T010 | 020 | Low counter maximum | Repeat initialization/fallback/validation | All counters saturate | Host unit | Separate definition |
| RCF-T011 | 004,012,021 | Node IDs 1 and 31 | Initialize addressing and inspect all getters | Exact base+node standard IDs; version unchanged | Host unit | No CAN HAL |
| RCF-T012 | 004,012 | Node ID 2 | Run CAN protocol request/response test | Request 0x202 accepted, response 0x222; node-1 frame unclaimed | Host integration | Mock service |
| RCF-T013 | 004,012 | Node ID 31 | Run telemetry and update routing tests | All IDs share node 31 and no default-node leak | Host integration | Mock service/storage |
| RCF-T014 | 006 | Period minima/maxima | Advance mocked ticks | Exact configured cadence and wrap-safe scheduling | Host integration | No bus |
| RCF-T015 | 005,013 | Unit addresses 1/247 | Address/foreign frames and read register 0x0001 | Matching server and reported unit | Host integration | RS-485 mocked |
| RCF-T016 | 007,014 | Valid custom channel config | Initialize adapter, submit raw window | Engineering/range behavior uses supplied coefficients | Host integration | ADC HAL mocked |
| RCF-T017 | 010,017,019 | Relocated build, no F-RAM | Startup source review/build | No STANDBY transition; outputs safe; diagnostic path retained | Build/review | Do not flash relocated |
| RCF-T018 | 012 | Full source | Search `CanService_TryReceive` | Dispatcher remains sole application caller | Review | No target action |
| RCF-T019 | all software | Feature complete | `git diff --check`, clean full CTest and three builds/layout gates | PASS | Build/host | No output command |
| RCF-T020 | 009,011,015–016 | Unique NUCLEO direct image | Flash; UART `e,p,v,o`; internal loopback | defaults/degraded, node/unit 1, protocol tests pass, outputs zero | Target/internal loopback | No RUN/fault clear/PWM |
| RCF-T021 | 008,017 | Fitted F-RAM with valid record | Reset | Exact record applied before consumers | HIL REQUIRED | Outputs disconnected |
| RCF-T022 | 009–010,019 | Fitted F-RAM | Corrupt/torn/wrong schema/invalid payload | Optional defaults or production INITIALIZING exactly | HIL REQUIRED | Controlled fixture |
| RCF-T023 | 007,014 | Custom two-channel CubeMX adapter | Provision two calibrations and inject standards | Correct voltage/current engineering values | HIL REQUIRED | Protected analog source |

## Execution Rules

- Host tests fake persistence and peripherals; they never write real F-RAM.
- Target diagnostics are read-only and shall not enter RUNNING, clear faults,
  acquire control, authorize update, or set nonzero output.
- The relocated image is build/layout tested only until production memories,
  provisioning, bootloader, and controlled HIL exist.
- No GPIO, ADC rank, CAN mode, USART, timer, or CubeMX-generated file changes in
  this feature.

## Execution Status — 2026-07-18

| Test IDs | Status | Evidence |
|---|---|---|
| RCF-T001–RCF-T011 | PASS | `runtime_configuration_host_test`: 604 assertions, zero failures; exact 84-byte vector, load policy, malformed/boundary matrix, saturation, and addressing getters. |
| RCF-T012–RCF-T016 | PASS | CAN protocol, telemetry, update transport, Modbus application/register map, and analog-monitor host integration tests passed in the clean 40-test CTest run. |
| RCF-T017 | PASS (BUILD/REVIEW) | Relocated Release image built with required-persistence policy and passed the `0x08010000–0x0807FFFF` ELF gate. It was intentionally not flashed. |
| RCF-T018 | PASS (REVIEW) | Production search found the only application call in `app/src/can_dispatcher.c`; service unit tests call the API directly by design. |
| RCF-T019 | PASS | `git diff --check`, 40/40 clean CTest, direct/relocated/bootloader clean builds, and all three ELF gates passed. |
| RCF-T020 | PASS | Unique NUCLEO-F446RE direct flash/verify, read-only UART, zero-output inspection, and safe 25/25 internal-loopback suite passed. |
| RCF-T021–RCF-T023 | HIL REQUIRED | Fitted F-RAM, corrupt-media fixture, and custom two-channel analog hardware are unavailable. No PASS claim is made. |

Detailed commands and raw target output are recorded in
`docs/test-results/runtime-configuration-2026-07-18.md` and its evidence file.
