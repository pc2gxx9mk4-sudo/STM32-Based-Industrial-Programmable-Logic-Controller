# Custom-Board Firmware Profile Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| CBF-T001 | FR-001-003, SR-006-007 | Default configure | Build without custom option | Development profile compiles and retains 1 DI/1 DO/1 ADC/4 PWM behavior | Build/host | No target |
| CBF-T002 | FR-001-002,019-021, SR-006 | Custom fake board symbols | Compile every custom profile source | 4 DI/2 DO/2 ADC/8 PWM code paths compile with warnings as errors | Host build | Fake HAL only |
| CBF-T003 | FR-004, SR-005 | Fake GPIO levels/tick | Exercise all four inputs, debounce, invalid sample | PC0 low is fail-safe trip; PC1-PC3 active high; channels independent | Host unit | No field voltage |
| CBF-T004 | FR-005-007, SR-002-003 | Fake output GPIO/driver fault | Request channels independently; change state/fault/fault-read result | Correct PB6/PB7, active-low enable, synchronous safe-off, fault-clear gate | Host unit | No load |
| CBF-T005 | FR-006, SR-004-007 | Custom output adapter | Enter RUNNING without requests | Both requested/applied outputs remain false and driver disabled | Host unit | Proves no automatic actuation |
| CBF-T006 | FR-008-011, SR-008 | Fake two-rank DMA | Submit 16 pairs, overwrite, start/error, stale/range cases | Independent channels and counters; channel-zero compatibility/fault only | Host unit | No ADC hardware |
| CBF-T007 | FR-008-009,016-017 | Development and custom runtime JSON | Encode/decode both exact profiles and every bound | One RE millivolt channel and VE millivolt/microamp pair encode exactly | Host unit | Temporary media |
| CBF-T008 | FR-012-013, SR-002,010 | Fake TIM8/TIM1 | Init/ramp/invalid/failure/safe-off all eight channels | Exact mapping; partial failure rolls complete bank safe; channel-zero wrapper unchanged | Host unit | Fake registers |
| CBF-T009 | FR-014 | Fake PC13 | Press/release through maintenance state machine | Custom input available, asserted-low, existing authorization/safe-stop policy unchanged | Host integration | No update writes |
| CBF-T010 | FR-015 | Fake status/fault states and ticks | Exercise all state transitions | PA5 pattern unchanged; PC5 on only in FAULT | Host unit | LEDs only |
| CBF-T011 | FR-016-017 | Factory package fixtures | Create both profile packages | Programming plans identify correct MCU; artifacts inspect and remain deterministic | Host integration | No programmer access |
| CBF-T012 | SR-006 | Intentionally wrong fake HAL shape | Validate profile | Missing labels fail compilation; wrong ADC/timer/CAN settings fail startup validation | Host negative | No target |
| CBF-T013 | all software | Implementation complete | `git diff --check`, clean Python/CTest, direct/relocated/boot builds and ELF gates | All runnable regression passes | Build/host | No target write |
| CBF-T014 | FR-001-021, SR-001,006,010-013 | Direct HAL VET6 configuration | Review shared Core conditionals and build custom direct/relocated/boot targets | Exact pins/peripherals/safe levels, clean builds, layout gates PASS | Build/static review | No flash yet |
| CBF-T015 | SR-001-003,005-006 | Assembled unpowered board; continuity checks complete | Current-limited first power/reset and read-only startup | Rails/reset/current valid; outputs/PWM safe; profile READY or fail closed | HIL REQUIRED | Loads disconnected |
| CBF-T016 | FR-004,014-015 | Logic-level board test | Toggle isolated DI/service and observe LEDs | Four input semantics, interlock, service, and both indicators exact | HIL REQUIRED | No 24 V until staged plan |
| CBF-T017 | FR-008-011 | Calibrated sources/meters | Sweep 0-10 V and 4-20 mA including faults/stale | Sampling/order/scaling/calibration/range behavior measured | HIL REQUIRED | Protected inputs only |
| CBF-T018 | FR-012-013, SR-002,004,010 | Logic analyzer; load connector disconnected | Manually command each PWM only under controlled RUN | Eight 20 kHz outputs/duty exact; every safe path immediately zero | HIL REQUIRED | Logic outputs only |
| CBF-T019 | FR-005-007, SR-002-004 | Current-limited supply and approved dummy loads | Manually request each output and inject nFAULT/STOP/fault | Independent switching and immediate driver disable verified | HIL REQUIRED | Thermal/current limits enforced |
| CBF-T020 | CAN requirements | External CAN transceiver and second node | Normal traffic, termination, errors, disconnect/bus-off/recovery | 500 kbit/s operation and local fail-safe recovery verified | HIL REQUIRED | No actuator commands |
| CBF-T021 | Full platform | Custom board and approved fixtures | UART, RS-485, storage, watchdog, boot/update/recovery/power-cut regression | Complete software architecture works on ordered hardware | HIL/FACTORY REQUIRED | Staged destructive-test plan |

## Execution Rules

- Automated on-target diagnostics remain read-only and never enter RUNNING,
  clear a real fault, assert a digital output, or set nonzero PWM.
- CBF-T018 and CBF-T019 use explicit manual/HIL authorization with loads
  disconnected or approved dummy loads; they cannot be marked PASS from host
  tests or source review.
- Internal CAN loopback evidence applies only to the NUCLEO profile. The custom
  profile requires a physical transceiver and a second external node.
- The latest user authorization selects checked-in direct HAL configuration.
  No second CubeMX project is created and CubeMX regeneration of the shared
  initialization files is prohibited unless the design is reopened.
- Existing test records remain historical evidence and are not rewritten as
  custom-board results.

## Current Execution Status

Execution date: 2026-07-26

| Test IDs | Status | Evidence boundary |
|---|---|---|
| CBF-T001–T011 | PASS | Custom and development code paths compiled with warnings as errors where host-testable; 47/47 CTest and 19/19 focused factory tests passed. |
| CBF-T012 | PASS | Required board labels remain compile gates; fake wrong ADC/DMA, TIM1/TIM8, and CAN mode/timing/recovery values all fail startup validation. |
| CBF-T013 | PASS | `git diff --check`, 47/47 clean CTest, 19/19 factory tests, six ARM builds, and six exact ELF layout gates passed. |
| CBF-T014 | PASS — BUILD/STATIC | The shared Core directly defines every frozen pin and peripheral. Custom direct/relocated/boot builds and default regression builds passed; custom-only DMA/TIM1 symbols and compile definitions were confirmed. |
| CBF-T015–T021 | HIL REQUIRED | No final board or serial device was connected; no flash, field I/O, external CAN, storage, update, or power-cut test ran. |

Detailed command output and image sizes are recorded in
`docs/test-results/custom-board-direct-hal-2026-07-26.md`. The earlier
`custom-board-firmware-profile-2026-07-26.md` record remains the historical
pre-authorization baseline.
