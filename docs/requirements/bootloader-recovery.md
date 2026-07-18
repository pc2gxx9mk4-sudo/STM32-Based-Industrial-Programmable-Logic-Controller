# Immutable Bootloader and Recovery Requirements

## Problem Statement

The application can stage and authenticate firmware and can persist boot
policy, but the reset path still executes the application directly. A separate
immutable image must keep every actuator safe, authenticate all executable
bytes, preserve a verified rollback copy before erasing internal Flash,
program and verify the relocated application, count trial boots durably, and
jump only through a valid Cortex-M4 vector table. The application must confirm
a trial only after a bounded period of healthy, fault-free STANDBY operation.

## Scope

In scope:

- production Flash partition and separate direct-development profile;
- a 64 KiB bootloader target and 448 KiB relocated application target;
- exact external-NOR recovery-image format at `0x00100000–0x0017FFFF`;
- generic signed-image authentication for staging, recovery, and internal
  Flash sources;
- commit-last recovery copy from confirmed internal Flash;
- sector 4–7 internal-Flash erase/program/readback state machine;
- reset-vector and stack-pointer validation;
- metadata-driven install, trial, rollback, and fail-closed recovery actions;
- application trial-health confirmation from STANDBY;
- host fault injection, build/link/map gates, and safe target diagnostics.

Out of scope:

- provisioning a production private signing key;
- changing option bytes, RDP, write protection, or OTP on a development board;
- recovery commands over CAN/UART or automatic network download in bootloader;
- claiming resistance to invasive physical attacks on external F-RAM/NOR;
- physical power-interruption testing without fitted F-RAM and NOR;
- certification, EMC, environmental, or functional-safety qualification.

## Functional Requirements

| ID | Requirement |
|---|---|
| BLR-001 | The production bootloader shall link only within `0x08000000–0x0800FFFF`; the production application shall link only within `0x08010000–0x0807FFFF`. |
| BLR-002 | The existing direct-development application at `0x08000000` shall remain a separate, directly flashable default profile and shall never be combined with the production bootloader artifact. |
| BLR-003 | The relocated application shall set VTOR to `0x08010000` before enabling application interrupts. |
| BLR-004 | The bootloader shall reuse the reviewed CubeMX SPI2/GPIO profile and shall command global output enable, RS-485 direction, PWM-capable pins, and controlled outputs to safe inactive states before storage or Flash work. |
| BLR-005 | Recovery storage shall occupy only NOR `0x00100000–0x0017FFFF`, after staging slots A/B, with one exact 256-byte commit-last manifest and image data beginning at `0x00101000`. |
| BLR-006 | A recovery manifest shall bind generation, algorithm, key ID, release counter, target, length, CRC32, SHA-256, and Ed25519 signature using explicit little-endian serialization. |
| BLR-007 | Recovery initialization shall be read-only and classify erased, uncommitted, malformed, CRC-failed, semantically invalid, valid, and I/O-failed media. |
| BLR-008 | Recovery creation shall invalidate/erase the manifest before image modification, erase only the required recovery sectors, copy sequential page-bounded chunks, verify source CRC/SHA, write/readback the complete body, then write/readback the commit. |
| BLR-009 | Authentication shall validate target, length, algorithm, key ID, Ed25519 signature, CRC32, and SHA-256 before returning one complete `BootImageIdentity`. |
| BLR-010 | Signature validation shall occur before reading executable image bytes. Authentication shall read at most 256 image bytes per process step and shall keep caller output unchanged on failure. |
| BLR-011 | The internal programmer shall erase exactly sectors 4, 5, 6, and 7, program aligned 32-bit words with only final-word `0xFF` padding, and read back every programmed chunk. |
| BLR-012 | Internal programming shall refuse length outside 8–458,752 bytes, unaligned/out-of-partition addresses, source failure, unlock/erase/program/lock failure, or readback mismatch. |
| BLR-013 | After programming, the executor shall authenticate internal bytes against the same signed descriptor before recording installation or rollback completion. |
| BLR-014 | A jump shall require an 8-byte-aligned MSP in `0x20000000–0x20020000`, a Thumb reset handler wholly inside the active application image, and an exact authenticated identity. |
| BLR-015 | Before a jump the target adapter shall disable interrupts, SysTick, and bootloader peripherals, clear pending/enabled NVIC lines, set VTOR, issue barriers, set MSP, and branch. A jump function shall not return. |
| BLR-016 | Missing/corrupt/conflicting metadata, missing trust, authentication failure, media failure, illegal transition, or invalid vectors shall select safe recovery hold and shall never jump or erase an otherwise confirmed application. |
| BLR-017 | CONFIRMED shall authenticate installed bytes against a matching signed descriptor before jumping. |
| BLR-018 | INSTALL_PENDING shall authenticate candidate and current confirmed bytes, create or verify an exact confirmed recovery image, and durably store INSTALLING before internal erase. |
| BLR-019 | INSTALLING shall independently authenticate candidate and recovery, program/authenticate candidate internally, store TRIAL, durably increment attempt one, then jump. |
| BLR-020 | TRIAL shall authenticate installed candidate, durably increment attempts before each permitted jump, and request rollback after three recorded attempts without a fourth jump. |
| BLR-021 | ROLLBACK_PENDING shall authenticate recovery, restore/authenticate it internally, store prior CONFIRMED, and only then allow the restored image to boot. |
| BLR-022 | RECOVERY_REQUIRED shall have no automatic destructive action and shall remain in safe service hold. |
| BLR-023 | Every metadata transition shall use `BootPolicy` and shall be durably accepted by `BootMetadataStore` before the corresponding destructive action or jump. |
| BLR-024 | Bootloader work shall use a cooperative bounded state machine; one process call may perform at most one 256-byte read/program chunk or one unavoidable hardware sector erase. |
| BLR-025 | The application trial monitor shall be disabled unless valid TRIAL metadata matches product and `FIRMWARE_RELEASE_COUNTER`. |
| BLR-026 | Trial health shall require 10,000 ms continuous STANDBY, no active fault, safe PWM, safe digital outputs, required module readiness, safety input inactive, and watchdog refresh enabled. |
| BLR-027 | Any unhealthy observation shall reset the health interval. RUNNING shall never count toward confirmation, and the monitor shall never clear faults, enter RUNNING, or drive outputs. |
| BLR-028 | Successful health qualification shall create the exact `BootPolicy_ConfirmTrial` successor and store it once; write failure shall remain unconfirmed for bootloader retry/rollback handling. |
| BLR-029 | Diagnostics shall expose stable English state/result strings, bounded counters, last failure, progress, and whether any erase/program/jump/confirmation occurred. |
| BLR-030 | The target trust-store default shall remain zero-key/fail-closed until a separate release process provisions reviewed public-key bytes. |

## Safety and Security Requirements

| ID | Requirement |
|---|---|
| BLR-031 | The external output-enable circuit shall default inactive in hardware throughout reset. Firmware shall command the generated safe GPIO levels immediately after the minimum clock setup and before storage, Flash work, or actuator-peripheral initialization; those levels shall remain safe throughout boot, install, rollback, and recovery hold. |
| BLR-032 | No diagnostic or host test shall enter RUNNING, clear a real fault, set nonzero PWM, or program target internal Flash outside a controlled bootloader HIL fixture. |
| BLR-033 | The bootloader shall never mass erase, erase sectors 0–3, write option bytes/OTP, or expose an unauthenticated arbitrary write/jump command. |
| BLR-034 | Signed metadata and executable bytes shall be bound by exact identity; a boolean authenticity flag, release counter alone, or CRC alone is insufficient. |
| BLR-035 | Metadata/recovery CRC protects accidental corruption only. Production anti-rollback against a physical attacker requires a separately approved protected monotonic anchor or threat-model acceptance. |
| BLR-036 | A power loss before recovery commit shall leave the internal confirmed image authoritative; a loss after INSTALLING shall leave a committed authenticated recovery path. |
| BLR-037 | Any target Flash operation requires the STM32 PVD level-7 lower-bound interlock to report supply-safe before unlock/erase/program. The board supply shall constrain VDD to the x32-programming range, and the bootloader shall deliberately keep the independent watchdog disabled until its measured HIL policy is reviewed. |

## Timing and Resource Requirements

| ID | Requirement |
|---|---|
| BLR-038 | Production bootloader Flash usage shall not exceed 65,536 bytes and bootloader static RAM plus reserved stack/heap shall not exceed 131,072 bytes. |
| BLR-039 | Production application Flash usage shall not exceed 458,752 bytes and SRAM usage shall remain within 131,072 bytes. |
| BLR-040 | Authentication/copy/program chunk size shall be at most 256 bytes; no heap, recursion, or runtime `HAL_Delay()` is permitted. |
| BLR-041 | Tick comparisons shall use unsigned subtraction; all diagnostic counters shall saturate. |
| BLR-042 | Trial confirmation shall occur no earlier than 10,000 ms of continuous health and shall tolerate `HAL_GetTick()` wraparound. |

## Interfaces

- `BootImageAuthenticator_Init/Start/Process/GetIdentity/GetSnapshot`;
- `RecoveryImageStorage_Init/StartCreate/Process/Read/GetSnapshot`;
- `InternalFlashProgrammer_Init/Start/Process/GetSnapshot`;
- `BootloaderExecutor_Init/Process/GetSnapshot`;
- `BootJump_ValidateVectors()` and target no-return jump adapter;
- `ApplicationTrialMonitor_Init/Process/GetSnapshot`;
- existing `BootPolicy`, `BootMetadataStore`, `StagedImageStorage`,
  `NorFlashDevice`, `FramDevice`, and immutable trust-store interfaces.

## Acceptance Criteria

- all documents and implementations agree on addresses, byte layouts, states,
  attempt semantics, and fail-safe behavior;
- warning-as-error host tests cover every state, identity mismatch, vector
  boundary, erase/program fault, power-loss boundary, and health timer edge;
- default direct app, relocated production app, and bootloader build cleanly;
- linker/map/objdump gates prove vector and partition origins and sizes;
- full host regression and `git diff --check` pass;
- uniquely identified development target retains safe direct-profile behavior;
- production bootloader flashing and fitted-memory install/rollback remain HIL
  REQUIRED until the required memories and release public key exist.

## Assumptions and Open Questions

- Factory provisioning supplies one authenticated recovery manifest/image and
  initial CONFIRMED F-RAM record before production bootloader deployment.
- The newest confirmed application descriptor remains in one staging slot
  until the next candidate is finalized; factory descriptor is available in
  recovery storage.
- Production public-key provisioning and protected bootloader sectors require
  a release/security review and are not silently enabled on NUCLEO hardware.
- Physical-tamper anti-rollback is not claimed for mutable external metadata.
