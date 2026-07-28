# Project Roadmap

## Frozen Bare-Metal Milestone

The current milestone freezes the cooperative firmware as a reproducible
reference implementation. Completion requires:

1. a clean repository and curated public documentation;
2. complete native and factory-tool regression;
3. direct, relocated, and bootloader builds for RET6 and VET6 profiles;
4. exact vector and Flash-partition checks;
5. a recorded hardware-discovery result with no ambiguous flashing;
6. no-fast-forward merges through `integration/io-platform` into `main`;
7. publication of the retained feature/integration graph;
8. a bare-metal release tag after the merged commit is verified.

## Custom-Board Bring-Up

When the assembled PCB is available, use the frozen software image and the
current-limited procedure defined by the test plans. Keep field connectors and
loads disconnected until rail, reset, clock, SWD, UART, and zero-output states
are verified.

The ordered board still requires controlled evidence for:

- power rails, reset, current draw, SWD, and diagnostic UART;
- all four isolated inputs and the dedicated interlock;
- both analog channels across range, calibration, invalid, and stale cases;
- all eight PWM channels and every immediate safe-off trigger;
- two protected low-side outputs with approved dummy loads;
- external two-node CAN, RS-485/Modbus, termination, disconnect, and recovery;
- F-RAM and NOR identity/read/write behavior plus interrupted writes;
- provisioned signed update, trial confirmation, rollback, and recovery;
- watchdog resets and power interruption under controlled conditions.

## FreeRTOS Version

FreeRTOS development begins only after the bare-metal release is frozen. It is
an architectural port, not a set of ad hoc tasks around the current loop.

### Phase RTOS-1: Architecture and Timing Model

- define task ownership and prohibit multiple owners of a hardware FIFO;
- assign periods, deadlines, priorities, and worst-case execution budgets;
- define queues, notifications, event groups, mutexes, and timeout behavior;
- define ISR-to-task handoff and interrupt-priority rules;
- calculate static task stacks, heap policy, and total RAM margin;
- define watchdog supervision and startup/shutdown sequencing;
- preserve the synchronous safe-output API outside delayed worker paths.

Exit gate: requirements, design, failure analysis, and a complete test matrix
are reviewed before implementation.

### Phase RTOS-2: Port and Host-Testable Abstractions

- add a platform-neutral scheduler/clock boundary;
- migrate safety sampling and output enforcement first;
- migrate communication dispatch without changing CAN protocol 1.0;
- serialize SPI storage ownership and bound update work;
- retain native unit tests and add scheduler/concurrency tests;
- prove static allocation and queue-full failure behavior.

Exit gate: all bare-metal behavioral tests have RTOS-equivalent coverage, and
the RET6 and VET6 images pass memory/timing gates.

### Phase RTOS-3: Target Regression

- repeat safe NUCLEO diagnostics without automatic actuation;
- measure task periods, jitter, stack high-water marks, and CPU idle margin;
- exercise bus saturation, queue exhaustion, storage latency, and watchdog
  recovery;
- rerun the complete custom-board HIL matrix when hardware is available.

Exit gate: no safety, protocol, persistence, update, or recovery regression;
measured timing and resource margins meet the frozen requirements.

## Productionization Beyond the Portfolio Prototype

The following work is deliberately not represented as complete by either
software version:

- independent schematic/layout and safety analysis;
- EMC, ESD, EFT, surge, thermal, vibration, and environmental validation;
- manufacturing test fixtures and per-unit traceability;
- protected production key ceremony and HSM-backed signing;
- secure option-byte/readout-protection policy and recovery procedure;
- enclosure, field wiring, isolation/creepage, and installation review;
- applicable electrical, machinery, and functional-safety certification.
