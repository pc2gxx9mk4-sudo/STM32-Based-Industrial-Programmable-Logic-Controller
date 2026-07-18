# Boot Metadata and Rollback Policy Requirements

## Problem Statement

An authenticated staged image is not yet bootable. The controller needs a
power-loss-tolerant record of the confirmed image, requested candidate,
destructive installation boundary, trial attempts, confirmation, and rollback
state. Version policy must prevent a signed but older image from replacing the
highest confirmed release.

## Scope

In scope:

- an exact 128-byte little-endian boot-metadata record;
- eight redundant commit-last records in F-RAM `0x0800–0x0BFF`;
- read-only recovery and serial-number generation selection;
- pure, deterministic anti-rollback and boot-state transitions;
- confirmed, install-pending, installing, trial, rollback-pending, and
  recovery-required states;
- a maximum of three trial boots before rollback;
- identity matching using product, release counter, length, CRC32, and SHA-256;
- diagnostic snapshots and host fault injection;
- a provisional STM32F446RE boot/application/recovery partition contract.

Out of scope:

- changing the current application linker address or vector table;
- erasing/programming internal Flash;
- copying an image between internal Flash and external NOR;
- executing a vector-table jump;
- application health-delay automation or software reset;
- provisioning signing keys or changing option bytes/readout protection;
- CAN/UART commands that request installation;
- claiming functional-safety or secure-boot certification.

## Functional Requirements

| ID | Requirement |
|---|---|
| BPR-001 | All persistent fields shall use explicit little-endian serialization; C structure layout shall never be written directly. |
| BPR-002 | One record shall be exactly 128 bytes and one record body/CRC shall be committed before a separate four-byte commit marker. |
| BPR-003 | Eight records shall occupy only F-RAM `0x0800–0x0BFF`; all existing configuration, counter, and fault-history regions shall remain unchanged. |
| BPR-004 | Initialization shall be read-only and shall classify empty, uncommitted, malformed, CRC-failed, valid, I/O-failed, and generation-conflict records. |
| BPR-005 | The newest valid record shall be selected using modulo-32-bit serial comparison; equal generations with different content and exact half-range ambiguity shall fail closed. |
| BPR-006 | A store shall invalidate the target commit, write the complete body, read back and compare the body, write the valid commit, and read back the commit. |
| BPR-007 | Caller outputs shall remain unchanged on failed load/store operations. |
| BPR-008 | A valid image identity shall include nonzero product ID, nonzero monotonic release counter, length from 8 through 458,752 bytes, CRC32, and a non-uniform 32-byte SHA-256 digest. |
| BPR-009 | A candidate shall be accepted only when its product matches the confirmed product and its release counter is strictly greater than the confirmed release counter. |
| BPR-010 | Factory-confirmed metadata creation shall require one valid current image identity and shall not occur automatically during application startup. |
| BPR-011 | An install request shall preserve the complete confirmed identity and bind the candidate identity, staged slot, and staged generation. |
| BPR-012 | The destructive installation boundary shall not be entered until a caller records that the confirmed recovery image was copied and independently verified. |
| BPR-013 | Installation completion shall require an installed identity exactly matching the bound candidate and shall enter TRIAL with zero recorded attempts. |
| BPR-014 | Before each trial jump, metadata shall be durably advanced. Attempts one through three may boot the trial; a subsequent boot shall enter ROLLBACK_PENDING without another trial jump. |
| BPR-015 | Trial confirmation shall require an exact running/candidate identity match, promote that identity to confirmed, and clear trial/candidate/recovery state. |
| BPR-016 | Rollback completion shall require an exact restored/confirmed identity match and return to CONFIRMED without lowering the confirmed release counter. |
| BPR-017 | Any unrecoverable executor failure may transition to RECOVERY_REQUIRED; no normal application boot action shall be selected from that state. |
| BPR-018 | State transition functions shall be pure: input metadata is never modified and output changes only on success. |
| BPR-019 | The store and policy shall expose cached, read-only diagnostics with saturating counters and stable English result/state strings. |
| BPR-020 | Current application startup may inspect the store and print diagnostics but shall not create, update, confirm, install, rollback, reset, or jump automatically. |

## Safety and Security Requirements

| ID | Requirement |
|---|---|
| BPR-021 | Missing F-RAM, no valid record, ambiguous records, unsupported format/state, or I/O failure shall never authorize candidate installation. |
| BPR-022 | Authentication and anti-rollback are independent gates; this module shall not accept a boolean authenticity claim in place of a bound image identity. |
| BPR-023 | Installation policy shall reject equal/older versions, target mismatch, oversized images, reserved slots, uniform digests, and illegal state transitions. |
| BPR-024 | A power interruption at every store-write boundary shall leave either the prior valid record or the complete new valid record recoverable, never a partially accepted record. |
| BPR-025 | Trial confirmation shall not require RUNNING and shall never command outputs; the future application health gate shall confirm only from stable, fault-free STANDBY. |
| BPR-026 | A metadata write failure shall not be treated as a successful transition or permit a destructive next action. |
| BPR-027 | The bootloader shall independently authenticate source/recovery/internal images; metadata CRC is integrity/error detection, not authenticity. |
| BPR-028 | No private signing key or secret shall be stored in F-RAM metadata or target source. |

## Timing and Resource Requirements

| ID | Requirement |
|---|---|
| BPR-029 | Initialization shall read at most eight 128-byte records and shall perform no write. |
| BPR-030 | One store shall use bounded transfers totaling at most 260 F-RAM bytes: invalidate commit, write/read body, write/read commit. |
| BPR-031 | No heap, recursive call, ISR business logic, or runtime delay shall be used. |
| BPR-032 | The current target build shall remain within 512 KiB Flash and 128 KiB SRAM; planned boot/application partition limits are separate build gates. |
| BPR-033 | The store shall accept only an initial CONFIRMED record, an exact policy-approved successor of the cached record, or an identical redundancy copy; a semantically valid arbitrary replacement shall be rejected. |

## Interfaces

- `FramDevice_GetSnapshot()`, `FramDevice_Read()`, and `FramDevice_Write()`;
- `BootMetadataStore_Init/Load/Store/GetSnapshot()`;
- `BootPolicy_CreateFactoryConfirmed()`;
- `BootPolicy_RequestInstall()`;
- `BootPolicy_RecordRecoveryVerified()`;
- `BootPolicy_RecordInstallComplete()`;
- `BootPolicy_PrepareTrialBoot()`;
- `BootPolicy_ConfirmTrial()`;
- `BootPolicy_RequestRollback()`;
- `BootPolicy_RecordRollbackComplete()`;
- `BootPolicy_RequireRecovery()` and action selection;
- cached UART storage diagnostic output.

## Acceptance Criteria

- protocol/design/test-plan documents agree on every record byte and state;
- all transition and persistence fault-injection tests pass under warnings as
  errors;
- every write prefix and verification failure is recovered correctly;
- no existing F-RAM region is accessed;
- `git diff --check`, clean ARM build, and full host regression pass;
- the uniquely identified target, when available, reports the absent-media
  store as not ready with zero writes and safe outputs;
- internal Flash and real rollback tests remain explicitly NOT RUN or HIL
  REQUIRED until the bootloader module exists.

## Assumptions and Open Questions

- The provisional internal layout is bootloader `0x08000000–0x0800FFFF` and
  application `0x08010000–0x0807FFFF`; this must be proven by a later dedicated
  bootloader link/build gate.
- Confirmed recovery is planned in external NOR after the two existing staging
  slots. Exact recovery record addresses and copy protocol belong to the
  bootloader/recovery module.
- `FIRMWARE_RELEASE_COUNTER` is a monotonic release-policy integer independent
  of semantic version and CAN protocol version.
- F-RAM loss intentionally sacrifices availability rather than allowing an
  unauditable install; field service recovery remains required.
