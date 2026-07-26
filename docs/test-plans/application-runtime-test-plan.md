# Application Runtime Ownership Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| ART-T001 | FR-001,008-009 | Refactor complete | Parse `main.c` | At most 450 lines; only application include and three runtime calls remain | Host static | No target |
| ART-T002 | FR-002-004, SR-001 | Parsed `main.c` | Inspect call positions | Reset capture precedes HAL; init follows every MX init; process is inside loop | Host static | No target |
| ART-T003 | FR-005, SR-003-004 | Parsed runtime source | Inspect ordered process calls | Input/safety first; outputs before persistence/watchdog; trial last | Host static | No target |
| ART-T004 | FR-006 | Production sources | Search receive calls | Dispatcher remains sole `CanService_TryReceive()` caller | Host static | No target |
| ART-T005 | SR-005, failure behavior | Runtime host boundary | Process before init and initialize twice | Pre-init is no-op; initialization is idempotent | Host unit/static | Fake HAL only |
| ART-T006 | all host behavior | Existing tests | Clean configure/build/CTest | All existing and new tests pass with warnings as errors | Host regression | No target |
| ART-T007 | build/resource | Custom and default profiles | Build direct Debug, relocated Release, bootloader Release | All six builds warning-free and ELF layout gates pass | ARM build | No flash |
| ART-T008 | no behavior redesign | Source/config diff | Review peripheral and protocol files | No pin, timing, protocol, or CubeMX peripheral change | Static review | No target |
| ART-T009 | HIL behavior | Correct identified board | Capture UART and safe outputs after flash | Startup text/state and safe outputs match baseline | HIL REQUIRED | Do not flash unknown/custom-unassembled target |

## Execution Rules

- Requirements/design/test plan are committed before implementation.
- Structural tests check ownership and ordering but do not claim electrical or
  timing behavior.
- The complete existing host suite remains the application-module behavior
  regression.
- No automatic test may enter physical RUNNING, clear a fault, enable a load,
  write external memory, or set nonzero PWM.
- HIL remains NOT RUN when a uniquely identified safe target is unavailable.

## Completion Record

Execution date: 2026-07-26

| Test ID | Status | Evidence boundary |
|---|---|---|
| ART-T001 | PASS | Structural test measured 221 lines and found only the application-runtime include and API calls. |
| ART-T002 | PASS | Structural ordering check confirmed reset-before-HAL and application init after every visible MX init. |
| ART-T003 | PASS | Structural ordering check confirmed the frozen input/communication/output/persistence/watchdog process order. |
| ART-T004 | PASS | Production search and structural test found the only service call in `can_dispatcher.c`. |
| ART-T005 | PASS — STATIC | Pre-init no-op, reset-capture prerequisite, and duplicate-init return guards are present; no separate fake integration runtime was required. |
| ART-T006 | PASS | Clean host regression passed 48/48 CTest; focused factory regression passed 19/19. |
| ART-T007 | PASS | Six ARM builds and six exact ELF layout/vector gates passed. |
| ART-T008 | PASS | Branch scope contains only runtime docs, main/runtime composition, CMake membership, and the structural test; no peripheral/protocol source changed. |
| ART-T009 | NOT RUN — HARDWARE UNAVAILABLE | No matching serial device was detected, so no flash or UART/HIL claim was made. |

Actual commands, section usage, artifact hashes, and the hardware boundary are
stored in `docs/test-results/application-runtime-2026-07-26.md`.
