# Boot Metadata and Rollback Policy Design

## Architecture Position

```text
SignedImageVerifier AUTHENTIC identity
  -> future authorized install request
  -> BootPolicy pure transition
  -> BootMetadataStore (F-RAM commit-last journal)
  -> future immutable BootloaderExecutor
       -> authenticate staged/recovery/internal image
       -> copy recovery / program internal Flash / verify
       -> policy transition stored before every destructive action or jump
  -> future application health confirmation from fault-free STANDBY
```

This feature owns policy and metadata only. It deliberately cannot program
internal Flash, copy NOR, reset, or jump.

## Hardware and Partition Basis

ST RM0390 defines eight sectors for the 512 KiB STM32F446RE: sectors 0–3 are
16 KiB each, sector 4 is 64 KiB, and sectors 5–7 are 128 KiB each. The
provisional later-build contract is:

| Purpose | Internal Flash | Size |
|---|---:|---:|
| Immutable bootloader | `0x08000000–0x0800FFFF` | 64 KiB |
| Relocated application | `0x08010000–0x0807FFFF` | 448 KiB |

The application maximum is therefore 458,752 bytes even though one external
staging slot can hold 520,192 bytes. Boot policy is the narrower acceptance
gate. The later bootloader feature must prove that its complete crypto/SPI/
Flash/recovery image links within 64 KiB before this partition is approved.

A single large internal application area avoids an impractical asymmetric
dual-bank layout on this sector geometry. Rollback uses a verified external-NOR
copy of the last confirmed image. The immutable bootloader remains available
after an interrupted application erase/program operation.

## Components

```text
app/include/boot_image_identity.h
app/include/boot_metadata.h
app/include/boot_metadata_store.h
app/include/boot_policy.h
app/src/boot_metadata_store.c
app/src/boot_policy.c
```

`BootImageIdentity` is a value type. `BootPolicy` validates and transforms
metadata without I/O or global state. `BootMetadataStore` is the only module
that owns F-RAM `0x0800–0x0BFF` and the serialized record format.

Before writing, the store calls `BootPolicy_IsAllowedSuccessor()`. Empty media
accepts only an initial CONFIRMED record. Existing media accepts an exact
policy transition or an identical redundancy copy; it rejects an otherwise
self-consistent factory record, skipped state, altered identity, attempt jump,
or lower confirmed floor.

## Persistent Recovery

Initialization reads all eight complete records. An erased record is empty;
bad commit is uncommitted; bad magic/version/length/reserved/state is a format
or semantic failure; bad CRC is invalid. I/O failure makes the store not ready.

Selection uses RFC-1982-style unsigned modulo arithmetic. One candidate is
newer when `(candidate - reference)` is nonzero and less than `0x80000000`.
Equal generations with different record bytes, or a comparison exactly one
half-range apart, is a conflict. Conflict is fail-closed rather than resolved
by slot order.

No valid record is a clean NOT_FOUND result. Application startup does not seed
one. Factory/recovery tooling or the future bootloader must authenticate the
currently installed image before calling `BootPolicy_CreateFactoryConfirmed`
and storing the first record.

## State and Transition Flow

```text
CONFIRMED
  -> RequestInstall(newer bound identity) -> INSTALL_PENDING
  -> RequireRecovery ---------------------> RECOVERY_REQUIRED

INSTALL_PENDING
  -> RecordRecoveryVerified --------------> INSTALLING
  -> RequireRecovery ---------------------> RECOVERY_REQUIRED

INSTALLING
  -> RecordInstallComplete(exact candidate) -> TRIAL(attempts=0)
  -> RequestRollback -----------------------> ROLLBACK_PENDING
  -> RequireRecovery -----------------------> RECOVERY_REQUIRED

TRIAL
  -> PrepareTrialBoot attempts 1..3 --------> TRIAL + BOOT_TRIAL
  -> next PrepareTrialBoot -----------------> ROLLBACK_PENDING
  -> ConfirmTrial(exact candidate) ---------> CONFIRMED(new version)
  -> RequestRollback -----------------------> ROLLBACK_PENDING

ROLLBACK_PENDING
  -> RecordRollbackComplete(exact confirmed) -> CONFIRMED(old confirmed)
  -> RequireRecovery ------------------------> RECOVERY_REQUIRED

RECOVERY_REQUIRED
  -> no automatic exit
```

The confirmed release counter is monotonic. Rollback restores the existing
confirmed identity; it does not approve a downgrade or change the floor.

## Action Selection

Policy action selection is deterministic and read-only:

- CONFIRMED: boot confirmed only when installed identity exactly matches;
- INSTALL_PENDING: validate/copy candidate and preserve confirmed recovery;
- INSTALLING: resume verified candidate installation or restore confirmed;
- TRIAL: prepare a durably counted trial boot;
- ROLLBACK_PENDING: restore confirmed;
- RECOVERY_REQUIRED or any mismatch: enter recovery/service mode.

The executor must store the successful transition before acting. A failed
store means the action is not authorized.

## Anti-Rollback and Identity Binding

The release counter is an explicitly monotonic 32-bit product release number,
not semantic version and not `CAN_PROTOCOL_VERSION`. Candidate acceptance uses
ordinary numeric comparison and refuses wraparound; release counter exhaustion
requires a future format migration.

Both confirmed and candidate identities bind product ID, release counter,
length, CRC32, and SHA-256. Candidate slot/generation is also bound so a later
staging write cannot silently substitute a different record. The bootloader
still re-authenticates exact descriptor and image bytes; metadata does not
replace signature verification.

## Main-Loop Integration

Current application initialization calls `BootMetadataStore_Init()` only after
`FramDevice_Init()`. UART `e` prints the cached snapshot. No store or policy
mutation is called by current command/CAN paths.

The later relocated application will inspect TRIAL metadata and start a
non-blocking health timer. Confirmation shall require continuous fault-free
STANDBY, safe outputs, valid required interlocks, watchdog supervision, and
module readiness. It shall never enter RUNNING to confirm. Analog readiness is
required only when its configured monitor can assert a critical fault; it is
not introduced as an unconditional global RUN prerequisite.

## Concurrency and Error Handling

All calls are main-context only. F-RAM transfers are synchronous but bounded;
one store transfers at most 260 bytes. No ISR, heap, recursion, delay, or
dynamic queue is used. Counters saturate.

Missing media, scan I/O error, invalid record, generation conflict, write/read
failure, semantic mismatch, illegal transition, and attempt exhaustion all
have explicit results. No failure updates the caller's output or cached active
record.

## Rejected Alternatives

- Internal A/B application slots were rejected because F446 sector geometry
  produces asymmetric 192/256 KiB areas and constrains future application size.
- Storing only one metadata record was rejected because interruption could
  erase the only authoritative state.
- Two records were rejected in favor of eight to improve corruption and wear
  margin within the already free 1 KiB F-RAM region.
- Automatically trusting the current application on empty media was rejected
  because an application must not self-elevate without bootloader verification.
- Allowing equal-version reinstall was rejected because it complicates audit
  and anti-rollback; recovery restores the already confirmed identity through a
  separate path.
- Counting attempts after the trial jump was rejected because a crashing image
  may never execute the write.
- Confirming from RUNNING was rejected because update validation must not drive
  real outputs.
- Treating CRC-protected metadata as authenticated was rejected; the immutable
  bootloader must verify Ed25519 and content hashes independently.
