# Project Status

## Freeze Snapshot

| Item | Status |
|---|---|
| Snapshot date | 2026-07-28 |
| Release intent | Freeze and publish the bare-metal implementation before FreeRTOS development |
| Release tag | `baremetal-v1.0.0` |
| Freeze branch | `feature/baremetal-freeze` |
| Integration branch | `integration/io-platform` at freeze merge `bc7e2a3` |
| Stable branch | `main` after the approved no-fast-forward milestone merge |
| Development target | NUCLEO-F446RE / STM32F446RET6 |
| Custom target | Ordered STM32F446VET6 LQFP100 four-layer PCB |
| Runtime model | Bare-metal bounded cooperative main loop; no RTOS |
| Protocol | CAN protocol 1.0 (`0x10`) |
| Product class | Engineering and learning prototype; not certified |

## Software Baseline

The bare-metal architecture is implemented across the following domains:

- fail-safe system state, interlock, fault, reset, watchdog, and indicators;
- four digital inputs, two protected-output commands, two analog channels, and
  eight independent 20 kHz PWM channels;
- requested/applied output separation and synchronous safe-off;
- CAN protocol 1.0, exclusive control lease, telemetry, error recovery, and
  firmware-update transport;
- isolated half-duplex RS-485 service and read-only Modbus RTU application;
- shared SPI ownership for 32 KiB F-RAM and 16 MiB NOR Flash;
- versioned configuration, persistent fault history, operating counters, and
  staged update images;
- Ed25519-signed image verification, anti-rollback boot policy, immutable
  bootloader/recovery, and application trial confirmation;
- deterministic factory package creation plus independent inspection;
- dual STM32F446RET6 and STM32F446VET6 direct-HAL build profiles;
- CubeMX-shaped `main.c` with application ownership in
  `app/application_runtime`.

## Validation Boundary

The freeze regression on 2026-07-28 passed:

- 48 of 48 native CTest tests;
- 19 of 19 factory-provisioning Python tests;
- direct application, relocated application, and bootloader builds for both
  MCU profiles;
- exact vector-origin and Flash-partition gates for all six ELFs;
- structural enforcement that `CanDispatcher` is the sole production caller
  of `CanService_TryReceive()`;
- structural enforcement of the CubeMX-shaped `main.c` ownership boundary.

The exact commands, sizes, hashes, and hardware-discovery boundary are recorded
in `docs/test-results/baremetal-software-freeze-2026-07-28.md`.

The preserved custom-board, application-runtime, and freeze feature histories
were merged into integration at `83192fe`, `2fdfc84`, and `bc7e2a3`. The
resulting integration tree matched the tested freeze feature exactly. A second
integration run passed 48/48 CTest, 19/19 factory tests, all six clean ARM
builds, and all six ELF gates before the stable-branch merge.

## Hardware Evidence

Earlier NUCLEO-F446RE runs provide real evidence for UART diagnostics, reset
and watchdog behavior, PA0 analog acquisition, four prototype PWM outputs,
safe output states, CAN internal loopback, and absent-memory fail-closed
behavior. The four-channel logic-analyzer capture is retained in
`docs/test-results/evidence/io-pwm-logic-analyzer-2026-07-17.png`.

The final custom PCB has not completed controlled first power. Therefore the
following are not claimed as PASS:

- protected 24 V input and output electrical behavior;
- 0–10 V and 4–20 mA calibration and fault thresholds;
- eight-channel PWM on the STM32F446VET6 board;
- external CAN and RS-485 signal integrity, termination, and multi-node tests;
- fitted F-RAM/NOR operation and power-interruption recovery;
- real bootloader install, trial, rollback, and recovery with provisioned keys;
- EMC, thermal, environmental, reliability, and regulatory qualification.

These items remain HIL, factory, or release-process requirements. A clean ARM
build is not substituted for electrical evidence.

## Frozen Hardware Inputs

The user reports that the PCB and parts have been ordered. The repository
therefore treats the current nets, footprints, and procured parts as a
prototype baseline rather than silently redesigning them. Known assembly and
bring-up deviations are documented in `docs/bom.md`; the purchase list is
`docs/bom/PLC_V1_Digikey_Bills Of Materials.csv`.

## Next Version

FreeRTOS work is intentionally out of scope for this freeze. It should begin
from the frozen `main` release on a new integration line. The first RTOS work
must define task ownership, priorities, periods/deadlines, queue/event
boundaries, ISR handoff, watchdog supervision, storage serialization, stack
budgets, and proof that every existing fail-safe path remains synchronous and
bounded.
