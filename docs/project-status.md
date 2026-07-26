# Project Status

## Status Snapshot

| Item | Value |
|---|---|
| Date | 2026-07-26 |
| Active branch | `feature/application-runtime` |
| Parent feature branch | `feature/custom-board-profile` |
| Latest integrated feature | Factory provisioning at merge `e630a1f` |
| Phase 2 feature branch | `feature/can-control-lease` |
| Integration tip | `e630a1f merge: integrate factory provisioning` |
| Current milestone | CubeMX-shaped main ownership refactor complete; final-board HIL remains |
| Development target | NUCLEO-F446RE / STM32F446RET6 |
| Frozen custom target | STM32F446VET6 LQFP100 PCB and purchased BOM |
| CAN mode | CAN1 internal loopback, 500 kbit/s; NORMAL profile host-tested only |
| Protocol version | 1.0 (`0x10`) |
| Product status | Learning-oriented prototype; not production-certified |
| Procurement status | User reports PCB and complete material order placed; footprint/net choices are frozen |

## Application Runtime Ownership

The generated-style application entry file was reduced from 1,383 to 221
lines. `Core/Src/main.c` now exposes reset capture, HAL/clock startup, the exact
GPIO/DMA/UART/CAN/ADC/TIM/SPI initialization order, one application init call,
and one bounded loop call. Application policy, dependency readiness, startup
diagnostics, safety callbacks, storage/communication composition, and the
cooperative scheduler are owned by `app/application_runtime`.

A new structural CTest locks the line limit, USER CODE region pairing, MCU and
application call order, pre-init/idempotent guards, build membership, and
single CAN receive owner. The complete regression passed 48/48 CTest and 19/19
factory tests. Both board profiles passed direct and relocated application
builds; both bootloaders rebuilt unchanged; all six ELF partition gates passed.
No peripheral configuration, protocol layout, pin assignment, or bootloader
source changed. Evidence is in
`docs/test-results/application-runtime-2026-07-26.md`.

## Final Custom-Board Integration Gate

The ordered PCB uses `STM32F446VET6` in LQFP100. Application-level custom-board
adapters now cover four digital inputs, two protected output commands plus
driver enable/fault, two ADC channels, eight PWM channels, service input,
status/fault indicators, and normal-mode CAN. The final factory runtime profile
now encodes the ordered millivolt/microamp records and identifies the VET6.

The user's 2026-07-26 authorization replaced the earlier second-CubeMX-project
plan. Both targets now use one checked-in `Core` tree with
`INDUSTRIAL_CUSTOM_BOARD` selecting board-specific HAL pin and peripheral
values. This avoids a duplicate `.ioc`, `Core`, and `Drivers` hierarchy while
preserving the default NUCLEO build. The detailed LQFP100 configuration remains
frozen in `docs/io/stm32f446ve-cubemx-checklist.md` as the static HAL source
specification.

The direct, relocated, and bootloader custom ELFs now pass clean ARM builds and
exact partition/vector gates. The default NUCLEO versions also pass, 47/47 host
CTest and 19/19 factory tests pass, and negative host tests reject altered
ADC/DMA, PWM-timer, and CAN configuration. No serial device or final assembled
board was connected, so flash, startup UART, field I/O, external CAN/RS-485,
memory, update/recovery, and electrical safe-state evidence remain HIL or
factory required. Evidence is in
`docs/test-results/custom-board-direct-hal-2026-07-26.md`.

## Factory Provisioning and Release Packaging

The completed host-only feature generates deterministic public firmware-trust
headers and consumes an already signed update bundle, a matching bootloader,
and exact runtime JSON. It creates full 32 KiB F-RAM and 16 MiB NOR programmer
images, generation-1 configuration and CONFIRMED boot metadata, confirmed
recovery content, a derived manifest, and an ordered programming plan. A
separate inspector rederives every format, signature, hash, vector, erased
range, and cross-artifact identity without trusting JSON claims.

Factory commands accept public Ed25519 PEM only; private PEM is explicitly
rejected. The checked-in build remains fail closed with zero keys. An absolute
`FIRMWARE_TRUST_CONFIG_DIR` can supply the same generated public header to the
relocated application and immutable bootloader without editing firmware
source.

Nineteen focused Python tests and the complete 47/47 CTest suite passed during
the custom-profile regression. The earlier factory milestone also passed five
clean ARM builds covering default direct/relocated/bootloader and provisioned
relocated/bootloader profiles; every exact ELF partition gate passed. The real
provisioned ELFs were converted to binaries, signed with an ephemeral test key,
packaged, self-inspected, and independently inspected. No target, programmer,
CubeMX, CAN, or serial operation occurred. Evidence is in
`docs/test-results/factory-provisioning-2026-07-26.md`.

Real external-memory programming, power interruption, option-byte policy,
production HSM/key ceremony, per-unit traceability, and release approval remain
FACTORY HIL or RELEASE PROCESS REQUIRED. A generated package is not evidence
that hardware was programmed or is electrically safe.

## Runtime Configuration

The integrated startup owner now decodes one exact 84-byte little-endian F-RAM
schema containing CAN node ID, Modbus unit address, three telemetry periods,
and bounded analog calibration/range/timing records. All application and update
CAN identifiers derive from one immutable startup node. Modbus matching and
register 0x0001 use the same unit, while telemetry and the PA0 analog adapter
receive validated configured values before they start.

The direct image safely falls back to reviewed node/unit 1 defaults when F-RAM
is unavailable and reports a degraded source. The relocated image requires a
valid persistent record and otherwise remains in INITIALIZING. No live reload,
configuration-write command, CubeMX change, or output-changing diagnostic was
added.

Clean regression passed 40/40 CTest executables. Direct, relocated, and
bootloader images passed exact ELF gates at 189,056 bytes, 97,416 bytes, and
34,756 bytes of Flash. The unique NUCLEO-F446RE was flashed with only the
direct image; UART showed the expected default/degraded source, STANDBY, node
1, unit 1, all PWM/output values zero, and the safe CAN protocol diagnostic
passed 25/25. Evidence is in
`docs/test-results/runtime-configuration-2026-07-18.md`.

The feature was merged with `--no-ff` at `2634294`; the merged integration
tree passed another 40/40 CTest run and all three builds. Fitted-FRAM and
two-channel industrial analog tests remain HIL REQUIRED. `main` remains
unchanged.

## Physical Maintenance Authorization

The integrated manager now owns a pin-independent 50 ms debounce, 2,000 ms
continuous safe-STANDBY qualification, and a maximum 300,000 ms authorization
window. Raw maintenance intent inhibits CAN and UART RUN paths before command
processing. A target callback synchronously zeros PWM and digital outputs and
leaves RUNNING immediately; unsafe state, authorization timeout, explicit
revoke, or completion of an observed update session requires physical release
before re-arming.

The current NUCLEO profile intentionally declares the service input
unavailable and performs no GPIO read. Clean host regression passed 39/39
tests. Direct, relocated, and bootloader images passed their exact ELF gates at
183,400 bytes, 94,136 bytes, and 34,756 bytes of Flash respectively. The unique
STM32F446RE was flashed only with the direct application. Read-only UART
reported `input=UNAVAILABLE`, authorization/inhibit false, the existing real
FAULT preserved, and every PWM/output command zero.

Physical PC13 button timing and a complete fitted-memory update session remain
HIL REQUIRED. No CubeMX change was made. Evidence is in
`docs/test-results/maintenance-authorization-2026-07-18.md`. The preserved
feature history was merged with `--no-ff` at `44e9529`; `main` remains
unchanged.

## Immutable Bootloader and Recovery

The integrated feature now produces three independently gated images: the
default direct development application at `0x08000000`, the relocated
production application at `0x08010000`, and a separate immutable 64 KiB
bootloader. The bootloader owns exact signed-image authentication, commit-last
confirmed recovery creation, PVD-interlocked sector 4–7 programming and
readback, durable install/trial/rollback execution, Cortex-M vector validation,
and fail-closed recovery hold. The application confirms a trial only after
10,000 ms of continuous healthy, output-safe STANDBY operation.

All 38 host CTest executables passed. Clean ELF gates measured 179,432 bytes
for the direct Debug image, 92,040 bytes for the relocated Release image, and
34,756 bytes for the bootloader, with the exact frozen vector/partition
origins. The uniquely connected STM32F446RE was flashed only with the direct
artifact. Read-only UART evidence showed the direct trial monitor disabled,
zero trusted keys, absent memories fail-closed, a preserved real safety fault,
and zero requested/applied PWM, timer compare, output-enable, and digital
output values.

The production bootloader was deliberately not flashed: this NUCLEO lacks the
specified F-RAM, NOR, external reset-safe output-enable circuit, provisioned
release public key, and controlled power-cut fixture. Production install,
trial, rollback, PVD timing, and option-byte protection remain HIL/RELEASE
REQUIRED. No CubeMX change was needed. Detailed evidence is in
`docs/test-results/bootloader-recovery-2026-07-18.md`.

The preserved feature history was merged with `--no-ff` at `89e1d10`.
`main` remains unchanged.

## Boot Metadata and Rollback Policy

The feature freezes an exact eight-record, commit-last F-RAM journal in
`0x0800–0x0BFF`, pure anti-rollback state transitions, exact image-identity
binding, three durably counted trial jumps, rollback/recovery states, and a
store gate that accepts only an initial confirmed record, an exact approved
successor, or an identical redundancy copy. Current application startup is
read-only and cannot install, confirm, reset, jump, or write metadata.

All 32 host CTest executables passed. Focused coverage includes 130 policy and
1,507 store assertions, counter saturation, generation wrap/conflict, exact
media bytes, and 135 exhaustive write-prefix interruption points. The
warning-free ARM build uses 173,376 bytes Flash and 13,376 bytes RAM; ELF
SHA-256 is
`91a8997a3dd6ce5cb53aae680343239e98e7dfdc7a6ac357bd38f14e4495f179`.

The uniquely identified STM32F446RE was programmed, verified, and reset. UART
reported metadata `NOT_READY` with zero I/O because F-RAM is not fitted. The
real analog fault remained active; all four PWM requested/applied duties and
CCRs were zero and the digital-output applied mask was zero. No CubeMX change
was needed. Fitted-memory interruption and real install/trial/rollback remain
HIL REQUIRED. Details are in
`docs/test-results/boot-policy-2026-07-18.md`.

The final software partition layout is now proven by independent link/map/ELF
gates: a 64 KiB immutable bootloader at `0x08000000–0x0800FFFF` and a 448 KiB
application at `0x08010000–0x0807FFFF`. Physical update and rollback approval
still requires the fitted-memory bootloader HIL described above. The preserved
boot-policy history was merged with `--no-ff` into `integration/io-platform`
at `64f7974`; `main` remains unchanged.

## Signed Image Verification

The feature freezes signed-image policy 1.0: a 66-byte canonical message with
the `ICUP-SIGN-V1` domain, explicit little-endian descriptor fields, SHA-256,
and RFC 8032 Ed25519. Monocypher 4.0.3 is vendored from the checksum-verified
official archive with exact file hashes and license provenance. A cooperative
target verifier checks the signature before any image read, then rescans NOR
in at most 256-byte steps while holding an exclusive staged-storage read lease.

The host tool now creates signed descriptors through OpenSSL 3 and an external
encrypted Ed25519 PEM. It never generates or commits a private key, reads an
optional passphrase only from a named environment variable, verifies its own
signature, and writes atomically. The checked-in target trust store contains
zero public keys, so the development build deliberately fails closed until a
release-process review provisions public bytes.

All 29 host CTest executables passed, including 1,001,018 SHA-256 assertions,
2,181 verifier assertions, maximum-image scanning, cross-implementation
vectors, lease conflicts, media/digest failures, and 30 Python signer/bundle/
client cases. The warning-free ARM build uses 168,544 bytes Flash and 11,256
bytes RAM; ELF SHA-256 is
`5465fe91e7fbd7390c52726631c15250034e880f74f64949c9bc08cbf1236585`.

The uniquely identified STM32F446RE was programmed, verified, and reset. UART
reported `NO_TRUSTED_KEY`, zero verifier reads/bytes, absent NOR, and no lease.
The real analog fault remained active; all four PWM requested/applied values
and CCRs were zero, and the digital output applied mask was zero. Instrumented
crypto timing/stack and fitted-NOR signed/tamper/power-loss tests remain HIL
REQUIRED. Details are in
`docs/test-results/signed-image-verification-2026-07-18.md`.

No CubeMX change was required. Authentication does not imply bootability;
anti-rollback, persistent boot metadata, confirmation, rollback, and the
bootloader remain separate modules. The preserved feature history was merged
with `--no-ff` into `integration/io-platform` at `0dfe753`; the merged tree
passed 29/29 CTest executables and rebuilt warning-free with identical section
usage. `main` remains unchanged.

## CAN Update Host Client

The host-only feature adds an exact little-endian `ICUP` bundle format, strict
descriptor/image CRC32 and SHA-256 validation, text/JSON inspection, a bounded
stop-and-wait client, and an optional `python-can` 4.x adapter. Real transfer
requires explicit interface, channel, bitrate, node, slot, and physical
maintenance-authorization acknowledgement. The client uses byte-identical
timeout retransmission, complete response correlation, BUSY polling,
keepalive, a finite overall deadline, and one best-effort abort after active
session failures.

The tool accepts only an externally generated 114-byte descriptor and never
accepts a private key. Successful transfer means structural staging only;
inspection and reports explicitly retain `signature_verified=false`.

All 27 Python unit/CLI/fake-target cases passed, including maximum-size bundle,
all truncation boundaries, duplicate-safe retry, sequence wrap, malformed
responses, flow control, authorization refusal, deadline, interrupt, and abort.
The complete host CTest regression passed 27/27 executables. A warning-free
clean ARM build produced the unchanged 120,616-byte Flash / 10,560-byte RAM
image with SHA-256
`0282675983c14784e4877ef0149f3b56dd8f746109fc45987f97209a55213d09`.
Because target firmware was byte-identical to the already flashed transport
image, no redundant target programming was performed for this host-only
feature. External transfer remains HIL REQUIRED. Details are in
`docs/test-results/can-update-client-2026-07-18.md`.

No CubeMX change was needed. Cryptographic descriptor generation/verification,
anti-rollback, boot metadata, and bootloader/recovery remain separate modules.

The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `045d56f`. The merged tree passed all 27 CTest
executables and required no target rebuild work. `main` remains unchanged.

## Cost Target

The user has set a CAD 150–200 target for the controller electronics. Until
PCB planning freezes the accounting boundary, engineering shall track the
component BOM separately from PCB fabrication, assembly, shipping, taxes,
enclosure, cables, development tools, and test equipment. Reliability,
galvanic isolation, field protection, reset-safe outputs, and procurement from
authorized distributors are design gates and shall not be removed merely to
meet the target. Cost exceptions require an explicit trade-off review.

## CAN Update Transport

The feature adds a separate classic-CAN application-staging protocol on node-1
IDs `0x301` (control), `0x321` (data), and `0x341` (response). Normal CAN 1.0
layouts and `CAN_PROTOCOL_VERSION = 0x10` are unchanged; bootloader range
`0x600–0x67F` remains unused. The wire specification is
`docs/protocols/can-firmware-update.md`.

Version 1.0 uses stop-and-wait, four data bytes, a 24-bit block index, exact
latest duplicate replay, conflict rejection, a four-frame response queue, a
114-byte descriptor buffer, and one 256-byte image-page buffer. Image pages
flush through the authorized coordinator; the transport never owns NOR/SPI or
CAN RX FIFO consumption. A successful finalization is only a structural staged
commit, not an authenticity or bootability claim.

Normal-mode CanService filtering now uses one exact 16-bit list bank for normal
control plus the two update request IDs. Duplicate/invalid configuration and
remote frames fail closed. Internal loopback retains its accept-all diagnostic
filter. CanDispatcher remains the only receive consumer.

All 26 host executables passed. Focused evidence includes 2,878 transport and
158 CAN-service assertions. The warning-free build uses 120,616 bytes Flash
and 10,560 bytes RAM. The final ELF was programmed and verified on the uniquely
identified STM32F446RE. UART showed the update transport idle with zero
requests, the coordinator unauthorized, no NOR commands, and safe outputs.
Raw CAN loopback passed in 1 ms. Details are in
`docs/test-results/can-update-transport-2026-07-18.md`.

No CubeMX change was needed. External transfer, electrical filtering/timing,
throughput, interruption, and bus-off remain HIL REQUIRED. A host downloader,
cryptographic verifier, and boot/recovery policy remain separate software
modules.

The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `2353ec5`. The merged tree retained the verified
ELF SHA-256 value
`0282675983c14784e4877ef0149f3b56dd8f746109fc45987f97209a55213d09`
and passed all 26 host executables. `main` remains unchanged.

## Firmware Update Coordinator

The feature adds the transport-independent policy layer between future
CAN/UART download framing and `StagedImageStorage`. It owns one authorized
client/token session, a 1–60 s configurable inactivity timeout, keepalive,
sequential writes, explicit abort, authorization-loss handling, and the
one-way finalize boundary. It never accesses SPI/NOR or advances storage;
`PersistentStorageScheduler` retains that ownership after safe outputs run.

The session token is explicitly coordination state, not authentication. The
coordinator does not claim that a structurally committed candidate is signed,
bootable, or rollback-approved. Normal CAN 1.0 and the bootloader-reserved
`0x600–0x67F` range are unchanged.

All 25 host executables passed. The focused test passed 2,343 assertions,
including authorization loss, exclusive ownership, tick wrap, token wrap,
abort, finalize immunity to later timeout, failure mapping, and saturation.
The warning-free target build uses 110,316 bytes Flash and 9,952 bytes RAM.

The uniquely identified STM32F446RE was programmed and verified. With no NOR
or approved service input, UART reported `authorized=NO`, no active session,
and zero open/write/finalize/abort requests. A real analog-measurement fault
was preserved, PWM/digital outputs remained zero, and raw CAN loopback passed
in 1 ms. Details are in
`docs/test-results/firmware-update-coordinator-2026-07-18.md`.

No CubeMX change was made. The future service/boot input requires a separate
pin-allocation and CubeMX step performed by the user. Wire transport,
cryptographic verification, boot selection, confirmation, and rollback remain
separate modules.

The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `a95ca8f`. The merged tree passed another clean
warning-free ARM build at 110,316 bytes Flash and 9,952 bytes RAM and all 25
host executables. `main` remains unchanged.

## Staged Image Storage

The feature freezes two 512 KiB candidate slots in the first 1 MiB of the
16 MiB NOR, with a 4 KiB manifest sector followed by up to 520,192 image
bytes per slot. A fixed 256-byte little-endian manifest uses explicit format
and target identifiers, image length/CRC32, opaque SHA-256/signature fields,
a metadata CRC32, and a separately programmed `CMIT` marker. Structural
validity is intentionally not treated as cryptographic authenticity or boot
eligibility.

The cooperative state machine preserves the newest committed candidate,
erases only the alternate target's required sectors, accepts copied
page-bounded sequential chunks, verifies the streaming CRC, and writes the
manifest body before its commit marker. Abort is cooperative and never starts
another modifying operation or writes a commit marker. Equal or half-range
generation comparisons fail closed.

All 24 host executables passed. Focused coverage includes 1,915 staged-image
assertions and 31 scheduler assertions, including every manifest body/commit
byte prefix, erase/program failures, generation wrap/conflict, and abort while
low-level NOR work is active. The warning-free target build uses 107,044 bytes
of Flash and 9,828 bytes of RAM by section totals.

The uniquely identified STM32F446RE was programmed and verified. With no NOR
fitted, the firmware reported zero staged-image modifying commands and all
outputs remained zero during a real analog-undervoltage fault. Raw CAN
loopback passed in 2 ms; the complete protocol suite was correctly safety
gated. Physical NOR staging and power-interruption tests remain HIL REQUIRED.
Evidence is in
`docs/test-results/staged-image-storage-2026-07-18.md`.

No CubeMX change was required. Firmware transport, cryptographic verification,
anti-rollback, boot selection, confirmation, and rollback remain separate
modules.

The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `bea0503`. The merged tree passed another
warning-free clean ARM build at 107,056 bytes Flash and 9,832 bytes RAM and
all 24 host executables. `main` remains unchanged.

## SPI NOR Device Foundation

The integrated feature selects the Winbond `W25Q128JVSIQ` as the standard-SPI NOR
baseline: 16 MiB, 3.3 V, SOIC-8, industrial temperature, JEDEC `EF 40 18`,
256-byte pages, and 4 KiB sectors. It reuses the user-generated SPI2 profile on
PB13/PB14/PB15 and the reset-High PC4 chip select. No CubeMX change was needed
and the pin-conflict audit remains clean.

The low-level driver performs a read-only identity/status gate, bounded reads,
program precondition checks, WREN/WEL sequencing, and cooperative page-program
and sector-erase state machines. One `Process()` call performs at most one SPI
transaction. Program and erase use 10 ms and 1000 ms wrap-safe timeouts and
verify the resulting page or complete sector. Failure after a modifying
operation marks the device not ready; no chip-erase or status-write command is
implemented.

All 23 host executables passed. Focused evidence includes 6,176 NOR assertions,
439 shared-bus assertions, and 21 scheduler assertions. The warning-free clean
ARM build uses 102,204 bytes Flash and 8,800 bytes RAM. The uniquely identified
STM32F446 target was programmed and verified. With no NOR fitted, UART returned
ID `FF-FF-FF`, not ready, and zero program/erase requests and commands. Raw CAN
loopback passed in 2 ms; the full protocol suite was correctly blocked by the
real PA0 analog-undervoltage fault while all PWM requests, applied duties, and
timer compare registers remained zero.

Physical identity, read/program/erase timing, power-interruption, shared-bus,
retention, temperature/voltage, and PCB signal-integrity evidence remain HIL
REQUIRED. Staged-image metadata, download transport, authenticity,
anti-rollback, and bootloader behavior are separate future modules. Detailed
evidence is in `docs/test-results/spi-nor-device-2026-07-18.md`.

The four-layer feature history was merged with `--no-ff` into
`integration/io-platform` at `82b504e`. The merged tree passed another
warning-free clean ARM build at the same resource usage, `git diff --check`,
and all 23 host executables. `main` remains unchanged.

## Completed F-RAM Persistence Software Module

The feature establishes the external nonvolatile-memory foundation
without mixing in SPI NOR or bootloader work. The original software baseline
at completion was the Infineon `CY15B256Q-SXE`, a 32 KiB SPI F-RAM. The later
procurement-compatible update is recorded below.

The implemented software scope is one shared SPI2 owner, exact F-RAM identity and
status gating, explicit little-endian media serialization, two 256-byte
configuration slots, CRC32, verify-before-commit ordering, generation wrap,
fault recovery, saturating diagnostics, and host fault injection. Stored
payloads are not yet applied to CAN, Modbus, analog calibration, outputs, or
the RAM-only fault history.

The user-generated CubeMX profile configures SPI2 mode 0 at 5.25 MHz on
PB13/PB14/PB15, PA4 `FRAM_CS` initially High, and PC4 `NOR_CS` initially High,
with no pin conflict. Review also caught and removed CubeMX's reinserted direct
`MX_IWDG_Init()` call, preserving delayed watchdog ownership.

All 18 host executables passed 4,840 assertions. The warning-free clean target
build uses 85,340 bytes Flash and 5,960 bytes RAM. OpenOCD identified device ID
`0x10006421` with 512 KiB Flash, then programmed and verified the image. UART
reported SPI2 ready and, as expected with no device fitted, F-RAM not ready.
The cached snapshot showed ID bytes all `FF`, one identity failure, completed
CS cleanup, and zero successful writes. Raw CAN internal loopback passed in
1 ms.

The safe CAN protocol suite correctly refused to start after the unconnected
PA0 entered a real `ANALOG_UNDERVOLTAGE` fault. The firmware did not clear the
fault or bypass its STANDBY precondition; digital and PWM outputs remained
zero and Modbus remained read-only/RX-safe. Full protocol target regression
therefore remains blocked until the analog input has a valid test stimulus.

Procurement was rechecked on 2026-07-18. Because the original
`CY15B256Q-SXE` was not a stocked DigiKey Canada line, the in-stock
`FM25V02A-G` became the procurement baseline. It preserves the 32 KiB SOIC-8
electrical interface and media map but has a different exact RDID. The driver
now supports both reviewed identities and reports the detected model; all
other identities remain fail-closed. Physical validation of either device is
still HIL REQUIRED.

No physical F-RAM exists on the current NUCLEO board, so exact-device electrical
read/write, power-loss, retention, and signal-integrity evidence remain HIL
REQUIRED. Detailed evidence is in
`docs/test-results/fram-persistent-configuration-2026-07-17.md`.

The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `9e7ebcf`. The merged tree then passed another
warning-free clean ARM build at the same resource usage and all 18 host
executables. `main` remains unchanged.

## RS-485 / Modbus RTU Status

The current branch implements a read-only Modbus RTU server on USART3 at
38400-8E1. CubeMX configures PC10/PC11 AF7, PC12 as reset-Low direction, and
TIM2 as a 1 MHz 32-bit time base. The application supports FC03 and FC04 only;
it cannot request RUN, clear faults, or command outputs.

The software passed 15 host executables and 3,137 assertions. A clean target
build uses 75,808 bytes Flash and 5,504 bytes RAM. The identified
STM32F446RE was programmed and verified. UART reported the Modbus application,
server, and service ready in `RECEIVE_ACTIVE` / `RX_SAFE`, with zero transport
errors. Raw CAN loopback passed in 2 ms and the safe protocol suite passed
25/25 in 169 ms. The system remained STANDBY with no fault and every digital
and PWM request/applied value at zero.

External A/B signaling, DE timing at the transceiver, termination, bias,
protection, two-node interoperability, and noise/error recovery remain HIL
work because the current board has no RS-485 transceiver.

The complete feature history was merged with `--no-ff` into
`integration/io-platform` at `4b71c93`. The merged tree passed another clean
ARM build and all 15 host executables. `main` remains unchanged.

## Completed Digital Output Bank Module

The current feature starts from `integration/io-platform` at `51d02a6`. It
replaces the one-channel process-only output state with a pin-independent
two-channel requested/applied bank and an explicit immediate safe-off path.

The frozen scope includes:

- current-board PB5 behavior preserved through a one-channel adapter;
- future PB6/PB7 protected low-side commands;
- future PB5 global active-low driver enable and PB4 common-fault EXTI latch;
- TI DRV8803PWP as the preliminary 24 V driver baseline;
- ordered global disable, channel-off, rollback, and fault handling;
- local `FAULT_OUTPUT_CONTROL` mapped to the existing CAN internal-monitor
  classification;
- read-only UART diagnostics and zero-output target regression;
- no CubeMX changes and no PB4/PB6/PB7 application references in the current
  board profile.

The software feature is complete on `feature/digital-output-bank` with layered
documentation, implementation, test, and result commits. It passed 1,355 host
assertions, a warning-free clean ARM build, flash/verify, zero-output target
inspection, raw CAN loopback, and the 25-case safe protocol suite. A real
analog-undervoltage transition also exercised the critical-fault output
safe-off path without clearing the fault. The preserved feature history was
merged with `--no-ff` into `integration/io-platform` at `4d96bfe`; the merged
tree then passed another clean ARM build and complete host regression.

Future 24 V current, clamp energy, fault, thermal, transient, and isolation
claims remain schematic-review or HIL work. PB4/PB6/PB7 remain unconfigured;
no CubeMX change is needed until the future driver hardware profile is built.

## Completed Industrial Analog Input Platform

This feature starts from `integration/io-platform` at `bf26f96`. It separates a
fixed two-channel, HAL-independent bank from the current PA0 adapter while
preserving channel-zero CAN 1.0 layouts.

The completed scope includes per-channel filters, integer calibration, engineering
units, range confirmation, sample freshness, a post-valid measurement-loss
fault, acquisition diagnostics, and host coverage. PA1, ADC scan/DMA, and
generated GPIO/ADC remain unchanged until a future CubeMX step.

The feature passed 2,455 host assertions, a warning-free clean ARM build,
flash/verify on the identified STM32F446RE, a coherent PA0 read-only diagnostic,
raw CAN internal loopback, and the 25-case safe protocol regression. After the
protocol diagnostic the system remained in STANDBY with no fault and all
requested/applied digital and PWM outputs at zero.

The preliminary hardware baseline is a buffered high-impedance divider for
0–10 V and a buffered 120 Ohm shunt for 4–20 mA. Shared-ground versus isolated
architecture remains a schematic review gate.

Detailed evidence is in
`docs/test-results/analog-input-platform-2026-07-17.md`.

The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `f1ae235`. The merged tree then passed all 11 host
executables and another warning-free clean ARM build. `main` remains unchanged.

The cooperative bare-metal execution model remains approved. FreeRTOS is not
planned unless a formal review meets the triggers in
`docs/decisions/execution-architecture.md`.

The 2026-07-26 custom-board profile now supplies the previously deferred
two-rank normal-mode ADC1 DMA software adapter and two-channel runtime/factory
configuration. It passed host tests with fake DMA. PA1 routing, generated DMA
and NVIC code, calibration accuracy, and field behavior remain unverified until
the VET6 CubeMX tree and assembled-board HIL are available.

## Completed External CAN Interface Module

The external CAN feature was merged with `--no-ff` into
`integration/io-platform` at `bd5ca1f`. The preserved
`feature/external-can-interface` branch records the verified feature history.
`main` remains unchanged.

## Persistent Fault History Module

The active feature preserves the existing 16-record per-boot RAM history and
adds a deferred 896-record F-RAM circular journal in `0x1000-0x7FFF`. Accepted
fault transitions perform only the existing tick/RAM work plus a fixed queue
copy; SPI phases run later, after digital and PWM output processing. The
version-1 32-byte record uses explicit mappings, little-endian fields, CRC32,
and a marker-last five-phase append state machine.

All 20 host executables passed 37,386 assertions. The journal tests include
30,000+ assertions across the complete 28 KiB scan, corrupt fixed/semantic/CRC
fields, sequence and half-range conflicts, slot and identifier wrap, queue
overflow, every append phase, ambiguous final reads, and every byte prefix of
body/commit power interruption. The warning-free clean build uses 91,404
bytes Flash and 6,720 bytes RAM.

OpenOCD identified device ID `0x10006421`, programmed, and verified the target.
With no F-RAM fitted, boot performed no journal read/write and UART `j` reported
not ready. A later real analog-undervoltage transition produced RAM history
record `#1`; the unavailable persistence counter incremented while digital and
PWM outputs stayed zero. Raw CAN loopback passed in 1 ms. The full safe CAN
protocol suite correctly remained blocked by the real fault.

Physical F-RAM scan, append waveform, power-cut, retention, wrap, and final-PCB
signal/power evidence remain HIL REQUIRED. Detailed evidence is in
`docs/test-results/persistent-fault-history-2026-07-17.md`.

The preserved feature history was merged with `--no-ff` into
`integration/io-platform` at `bb2716e`. The merged tree then passed another
warning-free clean ARM build and all 20 host executables. `main` remains
unchanged.

The module freezes:

- PB8/CAN1_RX and PB9/CAN1_TX on AF9 with a complete LQFP64 package audit;
- TI ISO1042DW plus isolated 3.3 V-to-5 V power as the preliminary custom-PCB
  physical-layer baseline;
- explicit LOOPBACK and NORMAL service profiles without hand-editing CubeMX
  GPIO or generated CAN initialization;
- exact standard data-frame request filtering in NORMAL mode;
- required automatic bus-off management and automatic retransmission in NORMAL
  mode;
- BUS_OFF and RECOVERY_HOLDOFF states with a 1000 ms stable recovery interval;
- unconditional local lease invalidation, PWM safe-off, and STANDBY enforcement
  on newly observed bus-off;
- dispatcher-only RX FIFO ownership and mode-aware diagnostic gating.

Software and internal-loopback verification are complete. A clean ARM build
uses 54,336 bytes of flash and 3,456 bytes of RAM. Four host executables passed
757 assertions. The identified STM32F446RE was programmed and verified; raw
loopback passed in 2 ms and the safe protocol suite passed 25/25 in 168 ms.
External transceiver, two-node, physical bus-off, signal-integrity, protection,
and EMC evidence remain HIL REQUIRED.

## Completed I/O and PWM Module

The completed module remains on `feature/io-pwm-allocation`. The user
generated the current-board CubeMX profile, and the application now controls
four indexed TIM8 channels on PC6–PC9. The physical PA8 pin on this board is
forced to ground; TIM1 is disabled and PA8 remains unassigned.

The frozen redesign uses:

- TIM8_CH1–CH4 on PC6–PC9 for four current-board channels;
- TIM1 disabled and PA8 unassigned on the damaged board;
- the same four TIM8 channels plus TIM1_CH1–CH4 on PA8–PA11 for eight future-PCB
  channels;
- PB5 for the relocated development `OUTPUT_ENABLE` GPIO;
- explicit future BREAK reservations on PA6 and PB12;
- a complete provisional allocation for ADC, industrial digital I/O, CAN,
  RS-485, shared SPI storage, LEDs, service input, and debug.

Requirements, design, pin plan, and the test matrix were frozen before code.
The generated configuration, indexed PWM implementation, host tests, clean ARM
build, safe target flash, UART register inspection, CAN loopback regression,
and four-channel waveform HIL have completed. Physical safe-off latency remains
controlled HIL work.

The `.ioc` peripheral and pin records correctly select TIM8 and omit TIM1, but
CubeMX 6.16.1 retained an obsolete `MX_TIM1_Init` entry in its
`ProjectManager.functionlistsort` metadata. Generated declarations and startup
code correctly call `MX_TIM8_Init`; the historical metadata was not hand-edited.
The shared Core is now direct-HAL owned, so no further CubeMX regeneration is
planned unless the board design is explicitly reopened.

## Repository Audit

The repository root and firmware build root are distinct:

- Repository root: `~/Projects/industrial-controller`
- Firmware and CMake root: `~/Projects/industrial-controller/firmware/Industrial_Controller`

The Phase 2 branch was created from the completed Phase 1 CAN protocol branch.
At the start of the Phase 2 audit, the working tree contained only scoped CAN
control-lease work plus an untracked `AGENTS.md`. No unexplained changes were
found in CubeMX-generated peripheral files, the startup file, or the linker
script.

The pre-fix Phase 2 working tree completed a clean ARM GCC build with `-Wall`:

- Compiler: GNU Arm Embedded GCC 15.2.1
- Flash: 42,584 bytes of 512 KiB (8.12%)
- RAM: 2,928 bytes of 128 KiB (2.23%)
- Compiler warnings: none

This build is an audit baseline only. It does not establish protocol, timing,
safety, or hardware test completion.

## Verified Existing Baseline

The repository contains the following implemented baseline before Phase 2:

- Cooperative, non-blocking main loop without an RTOS
- Central system state machine with INITIALIZING, STANDBY, RUNNING, and FAULT
- Fault manager and RAM fault history
- Debounced safety input
- ADC sampling, moving-average filtering, and analog range faults
- Protected prototype digital output
- Prior baseline TIM1 channel 1 PWM at 20 kHz with requested/applied separation
  and ramping; replaced on the active feature branch by four TIM8 channels
- Independent watchdog and reset diagnostics
- UART diagnostic command interface
- CAN1 internal-loopback transport
- Single-owner CAN receive dispatcher
- CAN protocol Phase 1 with PING, GET_STATUS, validation, ACK/NACK responses,
  a bounded response queue, and seven safe integration diagnostic cases

## Frozen Phase 2 Scope

Phase 2 includes:

- Exclusive, time-limited remote-control ownership
- ACQUIRE_CONTROL, KEEPALIVE, and RELEASE_CONTROL
- Nonzero session-token generation and validation
- Lease durations from 100 through 5000 milliseconds, with a 1000 ms default
- RUN, STANDBY, CLEAR_FAULT, and SET_PWM_DUTY ownership enforcement
- Immediate local safe-output handling for release, timeout, faults, and
  transitions out of RUNNING
- Duplicate request replay and same-sequence conflict rejection
- Response-queue capacity checks before state-changing command execution
- Preservation of all seven Phase 1 diagnostic cases
- Safe Phase 2 internal-loopback diagnostics that do not enter RUNNING, clear
  faults, or request nonzero PWM

Phase 2 excludes:

- Periodic status, analog, diagnostic, and fault-event telemetry
- Rate limiting
- CAN bus-off recovery policy
- External CAN transceiver and physical-bus validation
- Modbus RTU, external storage, and bootloader work
- Automatic on-target tests that energize an actuator path

## Protocol Freeze Decision

The pre-release ACQUIRE_CONTROL response is frozen for protocol version 1.0 as:

| Byte | Meaning |
|---:|---|
| 0 | Protocol version |
| 1 | Sequence |
| 2 | Opcode |
| 3 | Result |
| 4 | Client ID |
| 5 | Nonzero session token |
| 6 | Effective lease duration in milliseconds, low byte |
| 7 | Effective lease duration in milliseconds, high byte |

The duration is a little-endian 16-bit unsigned value. The protocol remains
version `0x10` because Phase 2 has not been merged to `main` or released as an
external compatibility interface.

## Known Validation Boundary

Internal loopback can verify the MCU protocol path, dispatcher ownership,
bxCAN transmit/receive handling, and application responses. It cannot verify:

- An external CAN transceiver
- CANH/CANL voltage levels or signal integrity
- Termination or cable behavior
- Arbitration and acknowledgement by another physical node
- Error-passive, bus-off, or recovery behavior on a real bus
- EMC, ESD, surge, or industrial environmental performance

Tests that enter RUNNING, clear real faults, or request nonzero PWM require a
host test with mocked dependencies or a controlled HIL setup with a maintenance
interlock.

## Latest Verification

Commit `750fe56` was clean-built, flashed, and executed on the identified
NUCLEO-F446RE on 2026-07-16.

- Clean ARM GCC build: PASS, no warnings observed
- Flash and verify: PASS
- Raw CAN internal loopback: PASS, 2 ms
- Complete safe protocol suite: PASS, 21/21 in 164 ms
- Pre-test and post-test state: STANDBY, no fault, requested/applied PWM 0%,
  timer compare zero

The unsafe/nonzero-output, physical fault-clear, response-queue instrumentation,
and tick-wraparound cases remain classified as host-unit or controlled-HIL
requirements. External CAN validation remains hardware-required.

Detailed evidence is in
`docs/test-results/can-control-lease-2026-07-16.md`.

## Latest I/O and PWM Verification

The working tree based on `cdad506` was clean-built, flashed, and executed on
the identified NUCLEO-F446RE on 2026-07-17.

- Clean ARM GCC build: PASS, no warnings observed
- Host PWM tests: PASS, 8 groups and 317 assertions
- Flash and verify: PASS
- Startup: STANDBY, no fault, four requested/applied duties zero
- TIM8: four channels enabled, ARR 4199, all CCR values zero
- PA8: mode 0, AF0; TIM1 peripheral clock disabled
- PB5 `OUTPUT_ENABLE`: output mode, ODR low, software state disabled in STANDBY
  and during a latched analog fault
- UART manual selection: PASS, channels 0–3 and wrap to 0 with no duty change
- Raw CAN internal loopback: PASS, 2 ms
- Complete safe CAN protocol suite: PASS, 21/21 in 165 ms
- Logic-analyzer PWM HIL: PASS; PC6–PC9 all produced their corresponding
  waveforms, with one captured measurement at 75% duty and 20.067 kHz

Detailed evidence is in
`docs/test-results/io-pwm-allocation-2026-07-17.md`.

## Latest CAN Telemetry Verification

Implementation commit `f2ab557` plus its documentation-only result update was
clean-built, flashed, and executed on the identified NUCLEO-F446RE on
2026-07-17.

- Clean ARM GCC build: PASS, no warnings observed
- Host tests: PASS, four executables and 655 assertions
- Flash and verify: PASS
- Periodic internal loopback: PASS at the expected 100/500/1000 ms ratios
- CAN error snapshot: REC/TEC zero; warning/passive/bus-off zero
- Raw CAN internal loopback: PASS, 2 ms
- Complete safe CAN protocol suite: PASS, 25/25 in 168 ms
- Post-suite state: STANDBY, no fault, all requested/applied PWM and CCR values
  zero

The unconditioned PA0 prototype input later activated its real analog
undervoltage fault. The diagnostic correctly refused to start in that state,
did not clear the fault, and telemetry published the event. Detailed evidence
is in `docs/test-results/can-telemetry-2026-07-17.md`.

## Latest Digital Input Bank Verification

The feature started from `integration/io-platform` at `bd5ca1f` and added a
pin-independent, fixed-capacity four-channel debounce and validity bank. It was
merged back with `--no-ff` at `1ed51a3` after verification.
The existing PC13/B1 interlock now uses the bank through a safety adapter;
future PC0–PC3 pins remain unconfigured and unreferenced by the application.

- Documentation was frozen before implementation.
- Clean ARM GCC build: PASS, no warnings; 56,836 bytes Flash and 3,624 bytes
  RAM.
- Host tests: PASS, six executables and 1,007 assertions.
- Current-board flash/verify: PASS on STM32F446 Rev A, device ID `0x10006421`.
- UART `i`: one valid PC13 channel, released and inactive.
- Raw CAN loopback: PASS in 1 ms.
- Safe CAN protocol suite: PASS, 25/25 in 167 ms.
- Pre/post diagnostic: STANDBY, no fault, all four PWM requests, applied duties,
  and timer compares zero.

Two ISO1212 dual-channel receivers are the preliminary future four-input
hardware baseline. Receiver circuit values, IEC input type, PC0–PC3 CubeMX
generation, 24 V thresholds, physical safe-off, and EMC evidence remain HIL or
schematic-review work. Detailed evidence is in
`docs/test-results/digital-input-bank-2026-07-17.md`.

## Latest Digital Output Bank Verification

Feature commit `96e22d8` was clean-built, flashed, and executed on the
identified NUCLEO-F446RE on 2026-07-17.

- Documentation was frozen before implementation.
- Clean ARM GCC build: PASS, no warnings; 60,800 bytes Flash and 3,704 bytes
  RAM.
- Host tests: PASS, nine executables and 1,355 assertions.
- Current-board flash/verify: PASS on device ID `0x10006421`.
- UART `o`: one ready PB5 development channel with requested/applied zero.
- PB5 `OUTPUT_ENABLE`: GPIO output mode, ODR low, software state disabled.
- Raw CAN loopback: PASS in 1 ms.
- Safe CAN protocol suite after reset: PASS, 25/25 in 168 ms.
- Post-suite: STANDBY, no fault, PB5 low, all PWM requested/applied duties and
  timer compares zero.
- Later real analog undervoltage: fault preserved, output safe-off reason
  `CRITICAL_FAULT`, PB5 and all PWM outputs still zero.

Future DRV8803 hardware, PB4 fault EXTI, PB5 active-low global enable,
PB6/PB7 channel commands, 24 V loads, thermal behavior, clamp energy, shutdown
latency, and EMC remain HIL REQUIRED. Detailed evidence is in
`docs/test-results/digital-output-bank-2026-07-17.md`.

## Git Integration State

The verified feature history was merged into `integration/can-protocol` with a
no-fast-forward merge. The feature branch remains available for inspection and
was not deleted. The integration firmware tree matched the tested feature tree
and completed another warning-free build after the merge.

The PWM feature, including user-provided four-channel logic-analyzer evidence,
was merged with `--no-ff` into `integration/io-platform` at `286a9d7`. CAN
telemetry was subsequently merged at `6fafaf5`, external CAN readiness at
`bd5ca1f`, the digital-input bank at `1ed51a3`, and the digital-output bank at
`4d96bfe`. Every feature branch remains available; `main` remains unchanged.

`main` remains unchanged at `1b5656f`. No integration milestone has been merged
to `main`; that merge requires explicit user approval after review.

## Completion Gates

Phase 2 is complete only after:

1. Requirements, design, protocol, and test-plan documents agree.
2. The firmware passes `git diff --check` and a clean ARM GCC build.
3. Every executable safe software test is run and its real output is saved.
4. Hardware flashing occurs only after the connected target is identified as
   the intended NUCLEO-F446RE.
5. UART/internal-loopback results are recorded accurately.
6. Hardware-required tests remain explicitly marked `HIL REQUIRED`,
   `HOST UNIT TEST REQUIRED`, `NOT RUN`, or `BLOCKED`.
7. Work is committed in layers on the feature branch.
8. No merge to `main` occurs without explicit user approval.
