# SPI NOR Device Design

## Architecture Position and Ownership

```text
main cooperative loop
  -> PersistentStorageScheduler
       -> PersistentFaultHistory (highest persistence priority)
       -> NorFlashDevice (only while an operation is active)
       -> PersistentOperatingCounters
            -> StorageSpiBus (sole SPI2 and chip-select owner)
                 -> HAL SPI2 / PC4 NOR_CS
```

`NorFlashDevice` owns NOR command sequencing, device geometry, operation
buffers, timeouts, and verification. It never accesses HAL or GPIO directly.
`StorageSpiBus` remains the only module allowed to select an external memory
and transfers at most 256 bytes per HAL call.

## Public API

The device module exposes:

- `NorFlashDevice_Init(bus)` for the read-only identity/status gate;
- `NorFlashDevice_Read(address, data, length)` for bounded reads while idle;
- `NorFlashDevice_StartPageProgram(address, data, length, now_ms)`;
- `NorFlashDevice_StartSectorErase(address, now_ms)`;
- `NorFlashDevice_Process(now_ms)` to execute at most one transaction;
- `NorFlashDevice_IsBusy()` and `NorFlashDevice_GetSnapshot()`.

Start APIs validate and copy data but do not touch the SPI bus. Their accepted
request is advanced later by the scheduler.

## Command Set

| Command | Opcode | Use |
|---|---:|---|
| Read JEDEC ID | `0x9F` | Initialization identity gate |
| Read status register 1 | `0x05` | BUSY, WEL, and BP gate/polling |
| Read status register 2 | `0x35` | CMP and SUS gate |
| Read data | `0x03` | Precondition and readback verification |
| Write enable | `0x06` | Immediately before program or erase |
| Page program | `0x02` | One page-bounded program command |
| Sector erase 4 KiB | `0x20` | One aligned sector erase |

No chip-erase, status-write, quad, suspend, or reset command is implemented.

## State Machine

```text
IDLE
  page start -> PROGRAM_PRECHECK -> WRITE_ENABLE -> VERIFY_WEL
             -> ISSUE_PROGRAM -> POLL_BUSY -> VERIFY_PROGRAM -> IDLE

  erase start -> WRITE_ENABLE -> VERIFY_WEL -> ISSUE_ERASE
              -> POLL_BUSY -> VERIFY_ERASE (16 x 256-byte reads) -> IDLE

any modifying-operation transport error or timeout
  -> FAIL_CLOSED (ready=false, operation result retained, state IDLE)
```

Each phase performs no more than one complete shared-bus transaction. BUSY
polling returns immediately and is not attempted more than once per
millisecond. The page timeout is 10 ms and the sector timeout is 1000 ms,
measured from the command-issue tick with unsigned subtraction.

## Data Structures and Resource Limits

Static state contains:

- one injected callback bus;
- readiness, operation, phase, address, length, and time fields;
- one 256-byte caller-data copy for page program;
- one 256-byte scratch buffer for precheck/readback/erase verification;
- a cached diagnostic snapshot with saturating counters.

The driver uses 512 bytes of operation buffering and no heap. Addresses are
validated with subtraction-based bounds checks to avoid overflow.

## Transaction Helpers

Every command helper follows one cleanup path:

1. begin the NOR transaction;
2. transfer command/address bytes;
3. transfer or receive the bounded payload when applicable;
4. end the transaction unconditionally after a successful begin.

An error after begin still calls `end()`, which commands both chip selects
High. A modifying-operation transport error marks the device not ready. A
read-only call returns false and increments diagnostics without changing media.

## Initialization and Processing Order

Initialization order:

```text
StorageSpiBus_Init
-> StorageSpiBus_GetFramBus / FramDevice_Init
-> existing F-RAM consumers
-> StorageSpiBus_GetNorBus / NorFlashDevice_Init
-> UART startup summary
```

Main-loop order remains output-first. The persistence scheduler runs only
after safety, state-machine, immediate safe-output, fault, watchdog, command,
CAN, telemetry, and Modbus processing. Within persistence:

1. observe operating-state counters;
2. process one pending fault-journal record;
3. otherwise advance one active NOR transaction;
4. otherwise process one operating-counter checkpoint.

This preserves fault evidence priority while bounding NOR progress.

## Error Handling

- Identity/status mismatch: remain not ready; no modifying command.
- Invalid address, length, page crossing, or sector alignment: reject before
  an operation becomes active.
- Requested 0-to-1 program transition: fail precondition before WREN.
- WEL not set: fail closed before program/erase.
- BUSY timeout: fail closed; do not issue a later command.
- Readback mismatch: report verification failure and fail closed because media
  state is no longer trustworthy.
- Shared-bus failure: end any opened transaction and fail closed for an active
  modifying operation.

Reinitialization is required after a fail-closed modifying operation. The
module does not attempt an automatic reset, retry, protection change, or erase.

## Diagnostics

The cached snapshot includes identity, raw status bytes, readiness, operation,
phase, last result, address/length, and saturating request/completion/failure,
timeout, and bus-error counters. The existing external-storage UART command
prints this snapshot and does not access or modify media.

On-target diagnostics are intentionally read-only. Page program and erase are
HOST UNIT TEST REQUIRED and later HIL REQUIRED with the selected part fitted.

## Concurrency and ISR Considerations

All APIs run in the cooperative main context. The module is not called from an
ISR and does not implement locks for preemption. SPI transactions are
synchronous but bounded by the existing transfer-size and HAL timeout limits.

## Rejected Alternatives

- Blocking until erase completes: violates watchdog and safety-loop latency.
- Generic SFDP driver: unnecessary complexity for one frozen BOM part and
  weakens the explicit identity gate.
- Combining staged-image metadata with this driver: couples media mechanics to
  image authenticity and boot policy before those requirements are frozen.
- Automatically clearing status protection: creates an unsafe write side
  effect during initialization and hides unexpected hardware state.
- Running destructive target diagnostics automatically: unsafe on boards that
  may contain production or recovery data.
