# Staged Image Storage Requirements

## Problem Statement

The controller needs a power-loss-tolerant way to prepare and commit candidate
firmware images in external NOR without blocking the cooperative safety loop.
The existing NOR driver provides bounded page and sector operations but does
not define image slots, manifests, sequential transfer rules, or candidate
recovery.

## Scope

In scope:

- the frozen two-slot NOR layout and version-1 manifest format;
- read-only manifest recovery at initialization;
- cooperative target-slot erase;
- sequential, page-bounded image writes;
- streaming image CRC32;
- metadata CRC32 and commit-last finalization;
- generation ordering and preservation of the newest committed slot;
- cached diagnostics, scheduler integration, and host fault injection.

Out of scope:

- CAN, UART, USB, or Modbus update transport;
- SHA-256 computation or signature verification;
- signing-key provisioning or revocation;
- anti-rollback authorization;
- internal-Flash erase/program, boot jump, or boot confirmation;
- automatic on-target erase/program diagnostic;
- physical NOR electrical validation.

## Functional Requirements

| ID | Requirement |
|---|---|
| SIS-REQ-001 | The module shall implement exactly two 512 KiB slots using the approved version-1 layout. |
| SIS-REQ-002 | Initialization shall read only the first 256 manifest bytes of each slot and shall not erase or program NOR. |
| SIS-REQ-003 | A manifest shall be valid only when magic, version, length, slot ID, reserved bytes, semantic bounds, metadata CRC32, and `CMIT` marker are valid. |
| SIS-REQ-004 | Initialization shall expose zero, one, or two valid manifests and select the newest unambiguous generation using 32-bit serial arithmetic. |
| SIS-REQ-005 | Equal generations or a half-range generation difference shall produce a recovery conflict and leave staged storage not ready. |
| SIS-REQ-006 | Preparation shall accept a non-null manifest with target ID, firmware version, image length 1-520,192, expected image CRC32, declared SHA-256, signature algorithm, key ID, and signature fields. |
| SIS-REQ-007 | When a committed slot exists, preparation shall reject overwriting the newest committed slot and shall permit only the alternate slot. |
| SIS-REQ-008 | Preparation shall erase the target manifest sector and exactly the data sectors covering the declared image length. |
| SIS-REQ-009 | Erases shall be started and polled cooperatively through `NorFlashDevice`; no long wait or loop-until-complete is permitted. |
| SIS-REQ-010 | After preparation, writes shall require an exact sequential offset equal to bytes already committed. |
| SIS-REQ-011 | One write request shall contain 1-256 bytes, remain within one NOR page, and remain within the declared image length. |
| SIS-REQ-012 | The module shall copy caller data before returning and shall advance received length and streaming CRC only after verified NOR success. |
| SIS-REQ-013 | A second request shall be rejected while a prepare, write, or finalize operation is active. |
| SIS-REQ-014 | Finalization shall require the exact declared image length and a computed CRC32 equal to the expected CRC32. |
| SIS-REQ-015 | Finalization shall program manifest bytes 0-251 first and the four-byte commit marker in a separate verified operation. |
| SIS-REQ-016 | A successful commit shall update the cached slot record and next serial generation without re-reading media. |
| SIS-REQ-017 | The module shall expose cached per-slot manifests and an operation snapshot without media access. |
| SIS-REQ-018 | Manifest validity shall never be reported as image authenticity or boot eligibility. |

## Safety and Failure Requirements

| ID | Requirement |
|---|---|
| SIS-REQ-019 | No UART or startup diagnostic shall automatically prepare, erase, program, finalize, enter RUNNING, clear faults, or request nonzero output. |
| SIS-REQ-020 | Any NOR failure during preparation, write, or finalization shall stop the staged operation and leave the target manifest invalid. |
| SIS-REQ-021 | A failed operation shall never invalidate the preserved newest manifest in the alternate slot. |
| SIS-REQ-022 | Finalization CRC mismatch shall issue no metadata program command. |
| SIS-REQ-023 | Invalid, out-of-order, or busy requests shall not start a NOR modifying operation. |
| SIS-REQ-024 | The module shall use no heap, blocking delay, unbounded loop, or ISR business logic. |
| SIS-REQ-025 | Tick handling delegated to the NOR driver shall remain wrap-safe. |
| SIS-REQ-026 | Diagnostic counters shall saturate rather than wrap. |
| SIS-REQ-027 | Physical program/erase tests shall use an explicitly reserved scratch slot in a controlled HIL fixture. |

## Scheduling and Resource Requirements

| ID | Requirement |
|---|---|
| SIS-REQ-028 | One staged-storage `Process()` call shall cause at most one NOR SPI transaction. |
| SIS-REQ-029 | Storage arbitration order shall be fault journal, staged image, independent low-level NOR operation, then operating-counter checkpoint. |
| SIS-REQ-030 | Program and metadata buffers shall be fixed 256-byte arrays. |
| SIS-REQ-031 | Preparation shall erase only `1 + ceil(image_length / 4096)` sectors. |
| SIS-REQ-032 | The remaining NOR region from `0x100000` through `0xFFFFFF` shall not be accessed. |
| SIS-REQ-033 | A caller shall be able to request cooperative abandonment before commit; the module shall finish at most the already-active NOR operation, issue no commit, and return to IDLE with the target invalid. |

## Interfaces

- `StagedImageStorage_Init()` performs read-only manifest recovery.
- `StagedImageStorage_StartPrepare()` begins target-slot invalidation and erase.
- `StagedImageStorage_StartWrite()` accepts the next sequential chunk.
- `StagedImageStorage_StartFinalize()` validates length/CRC and commits metadata.
- `StagedImageStorage_RequestAbort()` abandons an uncommitted session without
  starting another media operation.
- `StagedImageStorage_Process()` advances one cooperative phase.
- `StagedImageStorage_HasPendingWork()` integrates with the persistence scheduler.
- `StagedImageStorage_GetSlot()` and `GetSnapshot()` provide cached diagnostics.

The future update coordinator is responsible for maintenance authorization,
controller-state policy, session ownership, transport replay protection, and
calling these modifying APIs. No current UART command invokes them.

## Acceptance Criteria

- Documents, constants, serialization, tests, and diagnostic output use one
  identical layout and field definition.
- Host tests cover recovery, malformed metadata, generation conflicts,
  preparation boundaries, every operation failure phase, sequential writes,
  CRC mismatch, interrupted metadata body/commit, and counter saturation.
- `git diff --check`, clean ARM build, and all host regressions pass.
- On the current board without NOR, startup remains safe and reports staged
  storage disabled with zero erase/program commands.
- Physical NOR write behavior remains explicitly HIL REQUIRED.
