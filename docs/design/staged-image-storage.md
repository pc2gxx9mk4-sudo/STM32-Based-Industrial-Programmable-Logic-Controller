# Staged Image Storage Design

## Architecture Position

```text
future maintenance update coordinator
  -> StagedImageStorage
       -> NorFlashDevice
            -> StorageSpiBus
                 -> SPI2 / W25Q128JV

main loop
  -> PersistentStorageScheduler
       -> fault journal
       -> staged-image state machine
       -> independent NOR operation
       -> operating counters
```

The module owns slot layout, manifest serialization, sequential-transfer
progress, streaming CRC32, and candidate-generation recovery. The NOR driver
continues to own commands, geometry enforcement, BUSY polling, timeouts, and
readback verification.

## Public Data Model

`StagedImageManifest` contains product target, firmware version, length,
expected CRC32, declared SHA-256, signature algorithm, key ID, and declared
signature. Cryptographic fields remain opaque and untrusted in this module.

`StagedImageSlotInfo` contains a `manifest_valid` flag, generation, and decoded
manifest. It deliberately does not contain `authenticated` or `bootable`.

The diagnostic snapshot contains readiness, recovery conflict, phase, target
slot, expected/received length, current erase address, computed CRC, low-level
wait state, last result, and saturating request/failure/success counters.

## State Machine

```text
IDLE
  StartPrepare
    -> PREPARE_ERASE
       -> NOR sector erase / completion, one sector at a time
       -> READY_FOR_DATA

READY_FOR_DATA
  StartWrite
    -> WRITE_DATA
       -> verified page program
       -> READY_FOR_DATA

READY_FOR_DATA with complete image
  StartFinalize
    -> FINALIZE_BODY
       -> program bytes 0-251
    -> FINALIZE_COMMIT
       -> program `CMIT`
    -> IDLE with manifest-valid slot

any modifying-operation failure
    -> FAILED (target remains manifest-invalid)

prepare/write/body-finalization before commit
  RequestAbort -> finish only an already-active NOR operation -> IDLE/ABORTED
```

`FAILED` is a stable diagnostic state. A new `StartPrepare()` may recover by
erasing the same eligible target slot after the low-level NOR device has been
explicitly reinitialized. The current module does not automatically retry or
reinitialize failed media.

Abort is rejected after the commit operation has been enqueued because validity
may already be crossing its one-way activation boundary. Before that boundary,
abort never starts a new erase/program and never writes `CMIT`.

## Low-Level Operation Handshake

The staged module stores whether one low-level request is awaiting completion.
If NOR is busy, one call to `StagedImageStorage_Process()` delegates exactly one
call to `NorFlashDevice_Process()` and returns. After NOR becomes idle, a later
call reads the cached low-level result, advances state, and may enqueue the next
low-level request. NOR start APIs perform no SPI transfer, preserving the
one-transaction scheduler limit.

## Preparation Flow

Preparation validates the manifest and slot-preservation policy, copies all
caller fields, assigns `newest_generation + 1`, resets the streaming CRC to
`0xFFFFFFFF`, and invalidates the cached target slot immediately. It computes:

```text
first erase = slot base
erase end   = image base + align_up(image_length, 4096)
```

One sector is erased at each state-machine step. The algorithm cannot reach the
reserved NOR region because slot and length checks precede address arithmetic.

## Sequential Write and CRC Flow

The writer accepts only `offset == received_length`. The physical address is
`slot_image_base + offset`. The chunk must fit the remaining declared length
and the current 256-byte page. Caller data is copied to a fixed buffer. After
the NOR driver reports verified success, the module updates CRC32 and received
length. Failed writes never advance either value.

The CRC uses reflected polynomial `0xEDB88320`, initial value `0xFFFFFFFF`, and
final XOR `0xFFFFFFFF`, matching existing project storage CRC conventions.

## Manifest Serialization and Recovery

All fields are written into a 256-byte array initialized to `0xFF`. Integer
helpers explicitly encode/decode little-endian values. Metadata CRC covers
bytes 0-247. Bytes 252-255 stay `0xFF` during body programming and are replaced
by ASCII `CMIT` only after the body program succeeds.

Initialization synchronously performs two bounded 256-byte reads. Blank,
uncommitted, malformed, semantically invalid, or CRC-corrupt records are
ignored as invalid slots. A transport failure fails initialization. If two
valid generations are equal or separated by `0x80000000`, selection is
ambiguous and the module fails closed.

## Initialization and Main-Loop Order

```text
StorageSpiBus_Init
-> FramDevice and F-RAM consumers
-> NorFlashDevice_Init
-> StagedImageStorage_Init (read-only)
-> UART startup summary
```

The persistence scheduler remains after output enforcement and communication
processing. Fault-journal evidence has priority over staged updates. No staged
API is called from ISR context.

## Diagnostics

Startup and UART `e` print cached staged-storage readiness, valid-slot mask,
newest slot/generation, phase, progress, and failure counters. These diagnostics
perform no media access. There is no UART erase, write, or finalize command in
this module.

## Failure Handling

- Invalid manifest/slot/order/page: reject before modifying NOR.
- Recovery transport error: storage not ready.
- Ambiguous valid generations: recovery conflict and not ready.
- Prepare/write/finalize low-level failure: phase FAILED, target invalid.
- Image CRC mismatch: phase FAILED without metadata write.
- Power loss before commit marker: target ignored on next initialization.
- Power loss after verified commit: target metadata is recoverable; later
  authentication still decides boot eligibility.

## Rejected Alternatives

- Blocking mass erase during `StartPrepare()`: violates cooperative latency.
- Random-order chunk writes: requires a large persistent bitmap and complicates
  interruption recovery; the maintenance transport can resend sequentially.
- Treating metadata CRC as authentication: CRC detects accidental corruption,
  not malicious images.
- Updating the newest committed slot: removes rollback evidence before a new
  candidate is valid.
- Adding destructive UART diagnostics: unsafe on any board containing a
  recovery image.
