# Runtime Configuration Requirements

## Problem Statement

`PersistentConfiguration` provides a power-loss-safe opaque payload store, but
the application never loads a schema or applies stored values. Communication
addresses, telemetry periods, and analog calibration therefore remain
compile-time-only even though product requirements call them configurable.
This feature freezes schema 1, validates it against the active hardware
profile, and applies one immutable startup snapshot before any consumer starts.

## Scope

In scope:

- exact 84-byte little-endian runtime-configuration payload schema 1;
- development defaults when persistence is optional or unavailable;
- fail-closed startup when a relocated production application requires a
  provisioned valid record;
- startup-only CAN node ID, Modbus unit address, telemetry periods, and analog
  channel calibration/range/timing;
- dynamic application/update CAN identifiers derived from one node owner;
- cached source/result diagnostics and host fault-injection coverage.

Out of scope:

- changing settings after initialization or without reset;
- CAN/Modbus/UART configuration-write commands;
- changing CAN bitrate, USART baud/parity, timer frequency, GPIO, ADC ranks,
  DMA, or any CubeMX-owned peripheral setting;
- persistent safety-interlock debounce, PWM ramp, maintenance authorization,
  watchdog, firmware-update security, output polarity, or protection limits;
- provisioning media or signing keys; that is a separate factory tool.

## Functional Requirements

| ID | Requirement |
|---|---|
| RCF-001 | `RuntimeConfiguration` shall be the sole decoder, validator, source selector, and cached owner of schema 1 values. |
| RCF-002 | The payload shall be exactly 84 bytes with magic `RCFG`, payload format 1, encoded length 84, zero reserved fields, and explicit little-endian scalar encoding. No C structure shall be cast to media bytes. |
| RCF-003 | Schema 1 shall contain CAN node ID, Modbus unit address, three telemetry periods, analog channel count, and two fixed-size analog channel records. Unused analog records shall be all zero. |
| RCF-004 | CAN node ID shall be 1–31. Application IDs shall remain base IDs `0x200/0x220/0x240/0x260/0x280/0x2A0` plus node ID. Update IDs shall remain `0x300/0x320/0x340` plus the same node ID. |
| RCF-005 | Modbus unit address shall be 1–247. USART3 remains the frozen 38400-8E1 CubeMX profile. |
| RCF-006 | Status period shall be 50–1000 ms, analog period 100–5000 ms, and diagnostic period 500–10000 ms. Values shall apply before telemetry initialization and remain immutable until reset. |
| RCF-007 | Stored analog channel count shall exactly match the active adapter policy. Unit and ADC raw maximum shall match that policy. Every calibration, threshold, confirmation, and stale field shall fall inside explicit per-profile limits. |
| RCF-008 | A valid loaded or recovered record shall be applied atomically to every consumer. A partial payload shall never be visible. |
| RCF-009 | When persistence is optional, not-ready/not-found/schema-mismatch/conflict/I/O/invalid-payload results shall use the complete reviewed default snapshot and report a degraded default source. |
| RCF-010 | When persistence is required, any failure to load one valid compatible payload shall make runtime configuration not ready and shall prevent INITIALIZING from transitioning to STANDBY. Safe defaults may initialize read-only diagnostics, but RUN shall remain unreachable. |
| RCF-011 | The direct development image shall use optional persistence. The relocated production image shall require provisioned persistence. |
| RCF-012 | CAN service filters, normal control protocol, diagnostics, telemetry, dispatcher routing, and update transport shall all use the same cached node-derived IDs. |
| RCF-013 | Modbus server matching and the read-only communication-profile register shall report the same cached unit address. |
| RCF-014 | `AnalogMonitor` shall initialize its current hardware channel using the validated runtime channel record. Initial invalid measurement shall remain profile-specific and shall not become a universal RUN prerequisite. |
| RCF-015 | No runtime configuration path shall enter RUNNING, clear faults, acquire a lease, authorize maintenance, write storage, or set a nonzero output. |
| RCF-016 | Snapshots shall expose readiness, required/loaded/default/degraded state, load result, active values, and saturated initialization/load/validation/fallback counters. |

## Payload Layout

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 4 | ASCII `RCFG` |
| 4 | 2 | payload format version = 1 |
| 6 | 2 | encoded length = 84 |
| 8 | 1 | CAN node ID |
| 9 | 1 | Modbus unit address |
| 10 | 1 | configured analog channel count |
| 11 | 1 | flags, must be zero |
| 12 | 2 | status telemetry period, ms |
| 14 | 2 | analog telemetry period, ms |
| 16 | 2 | diagnostic telemetry period, ms |
| 18 | 2 | reserved, must be zero |
| 20 | 32 | analog channel 0 record |
| 52 | 32 | analog channel 1 record or all zero |

Each 32-byte analog record is: unit `u8`, reserved `u8=0`, ADC maximum
`u16`, gain numerator `u32`, gain denominator `u32`, signed offset `i32`,
signed normal minimum `i32`, signed normal maximum `i32`, confirmation `u32`
milliseconds, and stale timeout `u32` milliseconds.

## Safety and Timing Requirements

| ID | Requirement |
|---|---|
| RCF-017 | Loading and application shall finish during startup before Modbus, CAN protocol, telemetry, or analog acquisition starts. |
| RCF-018 | Configuration shall never be reloaded while RUNNING or while communication queues are active. A reset is required to apply a newly provisioned record. |
| RCF-019 | Invalid or unavailable production configuration shall retain immediate safe outputs and INITIALIZING state indefinitely while UART/watchdog diagnostics continue. |
| RCF-020 | All validation and serialization shall be bounded, use fixed storage, avoid heap/recursion/delay, and use saturated counters. |
| RCF-021 | Runtime node selection shall not alter CAN protocol version `0x10`, opcode layouts, or node-ID base ranges. |

## Interfaces

- `RuntimeConfiguration_Init()`
- `RuntimeConfiguration_GetValues()`
- `RuntimeConfiguration_GetSnapshot()`
- `RuntimeConfiguration_Serialize()`
- `RuntimeConfiguration_ResultToString()` / `SourceToString()`
- `CanAddressing_Init()` and identifier getters
- startup-only configured initialization APIs for analog, telemetry, and
  Modbus owners.

## Acceptance Criteria

- all payload offsets, constraints, default values, and production-required
  behavior are documented before implementation;
- host tests cover exact bytes, every malformed field, every persistence load
  result, defaults, required failure, all node IDs, consumer agreement, and
  saturated counters;
- CAN Phase 1/2 and update transport regressions retain exact layouts and
  Dispatcher-only FIFO ownership;
- clean host/direct/relocated/bootloader builds and ELF gates pass;
- current NUCLEO reports default/degraded optional configuration, node/unit 1,
  original telemetry/analog behavior, and safe outputs;
- no CubeMX-generated file or `AGENTS.md` is committed and main is not merged.

## Assumptions and Open Questions

- The custom PCB analog adapter will supply a two-channel policy with tighter
  reviewed voltage/current calibration limits after CubeMX generation.
- Factory provisioning shall create the compatible F-RAM record before a
  relocated production image is released.
- Live reconfiguration requires a separate authenticated maintenance protocol
  and is not implicitly authorized by this startup feature.
