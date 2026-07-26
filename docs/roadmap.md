# Project Roadmap

## Roadmap Principles

Each milestone begins with a dependency audit and a frozen test matrix. Hardware
claims are limited to evidence actually collected on the development target.
Internal CAN loopback is never treated as external physical-bus validation.

## Milestone A: CAN Application Protocol

### Phase 1: Protocol Foundation — Implemented

- Stable CAN identifiers and protocol version
- Single receive-FIFO owner through CanDispatcher
- PING and GET_STATUS
- Fixed eight-byte requests and responses
- ACK/NACK result codes
- Bounded response queue
- Seven-case safe internal-loopback diagnostic

### Phase 2: Remote Control Lease — Complete on integration branch

- Exclusive ACQUIRE_CONTROL ownership
- KEEPALIVE renewal
- RELEASE_CONTROL
- 100–5000 ms lease duration
- Nonzero session token
- Protected RUN, STANDBY, CLEAR_FAULT, and SET_PWM_DUTY
- Immediate local safe-output path
- Duplicate response replay
- Same-sequence conflict rejection
- Safe Phase 2 internal-loopback diagnostic
- Build, target execution evidence, and layered commits

Exit gate: all executable safe tests pass, hardware-only cases are explicitly
classified, results are recorded, and the feature branch is ready for review.
No merge to `main` occurs without explicit approval.

### Phase 3: Telemetry — Complete on feature branch

- Periodic status
- Analog telemetry
- Fault events
- Diagnostic telemetry and exact query pages
- Query rate limiting and bus-load budget
- CAN transport error-state snapshots
- Internal-loopback observation without violating dispatcher ownership

Status: COMPLETE on `feature/can-telemetry`; requirements, design, protocol
layouts, implementation, clean build, 655 host assertions, target flash,
periodic internal-loopback observation, raw loopback, and the 25-case safe
protocol suite passed. The feature is ready for no-fast-forward integration.
External CAN electrical behavior remains a separate hardware milestone.

## Milestone B: External CAN Hardware

Status: SOFTWARE COMPLETE on `feature/external-can-interface`; hardware
selection, LQFP64 pin audit, mode validation, exact normal-mode filtering,
bus-off recovery, host tests, and internal-loopback regression are complete.
External CAN remains HIL REQUIRED because no transceiver or second node is
available.

- Select and review the CAN transceiver and protection network
- Add switchable or fixed 120-ohm termination as required
- Validate two-node communication in normal mode
- Exercise error warning, error passive, bus off, and recovery
- Capture oscilloscope or logic-analyzer evidence

## Milestone C: Industrial I/O

Status: THIRD MODULE SOFTWARE SCOPE COMPLETE and integrated at `f1ae235`.
The preserved `feature/analog-input-platform` branch retains the layered
history. The first module
was integrated at `1ed51a3`; the preserved
`feature/digital-input-bank` branch records the layered feature history. The
module separates a host-tested four-channel debounce/validity bank from the
current PC13 adapter, freezes the future PC0–PC3 profile, and plans an isolated
ISO1212-based 24 V front end without modifying CubeMX before hardware exists.
Clean build, 1,007 host assertions, flash/verify, UART input inspection, and
safe CAN regression passed. Protected 24 V input HIL remains open.

The second module implements a two-channel digital-output bank, immediate
safe-off integration, and a preliminary DRV8803 protected low-side stage on
future PB4–PB7 signals. The current PB5 development profile completed clean
build, 1,355 host assertions, flash/verify, zero-output inspection, raw CAN
loopback, and the 25-case protocol regression without changing CubeMX. Future
DRV8803 and 24 V validation remains HIL REQUIRED.

The third module defines a two-channel analog software bank, preserves
the current PA0 ADC adapter and CAN channel-zero compatibility, and plans
protected 0–10 V and 4–20 mA front ends. PA1 and ADC scan/DMA remain deferred
to a user-generated future CubeMX profile. The feature passed 2,455 host
assertions, clean ARM build, target flash/verify, PA0 diagnostics, raw CAN
loopback, and the 25-case safe protocol suite. Industrial analog electrical
validation remains HIL REQUIRED.

- Protected 24 V digital inputs
- Debounce and filtering
- Dedicated interlock semantics
- Protected low-side outputs
- Output feedback and diagnostics
- 0–10 V and 4–20 mA front-end requirements and calibration

## Milestone D: RS-485 and Modbus RTU

Status: SOFTWARE COMPLETE and merged with `--no-ff` into
`integration/io-platform`. The implemented scope is a read-only server so a
second remote-control path cannot bypass CAN ownership. External transceiver,
two-node, termination, protection, and signal-integrity work remains HIL.

- Freeze USART and DE/RE pin allocation
- Define frame timing and CRC ownership
- Define the register map and exception responses
- Validate half-duplex direction timing in HIL

## Milestone E: Persistent Storage

Status: F-RAM configuration, persistent fault history, and persistent
operating-counter software are merged with `--no-ff` into
`integration/io-platform`. The SPI NOR device foundation is also
software-complete and merged with `--no-ff`; physical F-RAM and NOR HIL remain
open. Staged-image storage is software-complete, target-verified, and merged
with `--no-ff` into `integration/io-platform` at `bea0503`.

The first feature covers the shared SPI owner, selected 32 KiB F-RAM,
exact identity/status gating, dual-slot versioned configuration, CRC32,
verify-before-commit power-loss recovery, and diagnostics. It deliberately
does not apply configuration to live modules or combine NOR/bootloader work.
The user-generated SPI2/CS profile passed conflict review; 18 host executables
passed 4,840 assertions, the clean target build and flash/verify passed, and an
absent-media target boot safely remained not ready with zero writes.

- FRAM abstraction
- Versioned configuration and CRC
- Persistent counters and fault history
- SPI NOR device foundation
- Staged-image storage and metadata
- Storage error and recovery behavior

The second storage feature is software-complete and merged with `--no-ff` into
`integration/io-platform`. It preserves the existing 16-record RAM
history while adding a
deferred 896-record F-RAM journal with explicit format mapping, CRC,
commit-last recovery, fixed queueing, and output-first processing. No CubeMX
change is required because it reuses the integrated SPI2/FRAM stack. All 20
host executables, the clean ARM build, flash/verify, absent-media boot, real
fault isolation, and raw CAN regression passed; physical journal HIL remains
open.

The third storage feature adds CRC-protected, commit-last boot/reset/RUN
counters in an eight-record circular F-RAM area with 10 s cooperative RUN-time
checkpoints. It is merged into `integration/io-platform`; all 22 host
executables, clean ARM build, flash/verify, absent-media boot, and safe raw CAN
regression passed. Physical F-RAM interruption HIL remains open.

The fourth storage feature freezes the `W25Q128JVSIQ` baseline and adds an
exact-identity/status-gated, fail-closed NOR driver with bounded reads and
cooperative page-program/4 KiB erase plus full readback verification. All 23
host executables, clean ARM build, flash/verify, absent-device zero-write
diagnostics, and raw CAN loopback passed. The full protocol target suite was
safety-gated by a real analog fault. Physical NOR HIL remains open; staged-image
metadata is the next storage feature and is not part of this driver.

The fifth storage feature freezes two 512 KiB candidate slots, an exact
256-byte commit-last manifest, cooperative bounded erase/program/finalize and
abort behavior, newest-candidate preservation, and scheduler ownership. All
24 host executables, the clean target build, flash/verify, absent-device
zero-write diagnostics, safe outputs, and raw CAN loopback passed. Physical
staging and power-interruption evidence remains HIL REQUIRED.

The sixth storage feature applies an exact 84-byte runtime schema before any
communication or analog consumer starts. It provides one immutable CAN node,
Modbus unit, telemetry schedule, and bounded analog profile; direct builds use
reviewed degraded defaults when F-RAM is absent, while relocated production
builds remain fail-closed in INITIALIZING. The feature passed 40/40 clean host
tests, three build/layout gates, target flash/verify, zero-output inspection,
and the 25-case safe CAN diagnostic. It is integrated at `2634294`. Physical
F-RAM and two-channel analog HIL remain open.

Factory provisioning and release packaging are SOFTWARE COMPLETE on
`integration/io-platform` at merge `e630a1f`. The offline tool creates deterministic
runtime-configuration media, initial CONFIRMED boot metadata, confirmed
recovery content, manifest/programming-plan evidence, and generated public
trust headers without accepting a private key. The custom-profile extension
supports both the RET6 development record and the ordered VET6 two-channel
record. Nineteen focused tests, the 47/47 complete host regression, five
default/provisioned ARM builds, all ELF
layout gates, and a temporary signed package plus independent inspection
passed. No device was accessed. Factory programmer, fitted-memory power-cut,
production key/HSM/MES, option-byte, and traceability gates remain HIL/RELEASE
REQUIRED.

## Milestone F: Boot and Recovery

Status: SOFTWARE COMPLETE ON `integration/io-platform`; FITTED-MEMORY,
PROVISIONED-KEY, POWER-CUT, AND OPTION-BYTE HIL/RELEASE GATES REMAIN. The
transport-independent authorized
update coordinator is software-complete and target-verified on
`feature/firmware-update-transport` and merged with `--no-ff` into
`integration/io-platform` at `a95ca8f`. The separate CAN application-staging
wire transport is software-complete and target-verified on
`feature/can-update-transport` and merged with `--no-ff` into
`integration/io-platform` at `2353ec5`. The host bundle/downloader is
software-complete and verified on `feature/can-update-client`, then merged
with `--no-ff` into `integration/io-platform` at `045d56f`. Signed descriptor
generation and cooperative target verification are complete on
`feature/signed-image-verification`: SHA-256, Ed25519, exact canonical bytes,
fail-closed trust configuration, staged-storage read exclusion, host signing,
clean build, host regression, flash/verify, and read-only UART validation all
passed. The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `0dfe753`; the merged tree passed 29/29 CTest
executables and rebuilt warning-free. Instrumented crypto and fitted-NOR
testing remain HIL REQUIRED. The separate boot-policy feature adds the exact
F-RAM journal, monotonic candidate acceptance, durable trial attempts,
confirmation/rollback transitions, exhaustive power-loss host tests, target
flash, and fail-closed absent-media diagnostics. The immutable bootloader
feature adds the three exact build profiles, generic boot authentication,
commit-last confirmed recovery, PVD-interlocked sectors 4–7 programming,
metadata-driven install/trial/rollback execution, vector validation/jump, and
the application health-confirmation monitor. All 38 host tests and three clean
ELF layout gates passed; the direct application was safely target-verified.
The production bootloader remains intentionally unflashed until fitted
F-RAM/NOR, a release public key, reset-safe output gating, and a controlled HIL
fixture exist.

- Flash/RAM budget
- Signed image format
- Anti-rollback and interrupted-update policy — software policy complete
- Boot confirmation and rollback — software executor and application gate complete
- Safe outputs throughout recovery — software path complete; reset/install pin timing HIL required

## Custom STM32F446VET6 Firmware Profile

Status: DIRECT HAL SOFTWARE AND CUSTOM ARM BUILDS COMPLETE; FINAL-BOARD HIL
OPEN

The profile feature preserves the NUCLEO generated tree and adds one explicit
custom-board boundary for 4 DI, 2 DO plus DRV8803 enable/fault, 2 ADC inputs,
8 PWM outputs, service input, two indicators, and normal-mode CAN. It also
extends factory media to the exact VET6/two-channel runtime identity. Custom
output requests default off, channel-one analog data does not invent a global
RUN interlock, CAN protocol 1.0 remains unchanged, and all automatic diagnostics
remain non-actuating.

The user authorized one shared checked-in Core tree instead of a second CubeMX
project. The custom branch now directly configures every frozen VET6 pin,
two-rank ADC1 DMA, TIM1/TIM8 PWM, CAN normal mode, UARTs, SPI2, safe GPIO
levels, and interrupt priorities. Custom and development paths passed 47/47
host tests, 19/19 focused factory tests, `git diff --check`, all six
direct/relocated/bootloader ARM builds, and all six ELF gates. No custom flash
or final-board result is claimed; those gates require the assembled board and
controlled HIL setup.

## Independent I/O Allocation Gate

Status: PIN PLAN AND DIRECT HAL CONFIGURATION FROZEN; DEVELOPMENT
LOGIC-ANALYZER HIL PASSED; FINAL-BOARD HIL OPEN

Before custom PCB approval, complete a dedicated `feature/io-pin-allocation`
branch covering:

- Every required ADC, UART, SPI, CAN, timer, and GPIO function
- STM32 alternate-function verification
- SWD, NRST, and boot-strap preservation
- FRAM/NOR shared-SPI decision
- Flash, RAM, peripheral, and timer budget
- CubeMX conflict review
- Input, output, communication, and power protection review

The frozen design allocates four TIM8 channels for the current damaged-PA8
development board and eight TIM8/TIM1 channels for the purchased PCB.
Requirements, design, pin plan, static HAL source configuration/review, indexed
application integration, host tests, clean builds, and development-board
zero-output validation are complete. Logic-analyzer-only nonzero waveform
testing passed on PC6–PC9.
Physical shutdown-latency measurement, loaded output-driver validation, and
final-PCB electrical review remain open controlled-HIL gates. PCB nets and
footprints are now frozen by procurement; software shall not redesign them.
