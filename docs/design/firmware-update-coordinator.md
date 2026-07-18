# Firmware Update Coordinator Design

## Architecture Position and Ownership

```text
future CAN/UART update transport
  -> FirmwareUpdateCoordinator
     -> StagedImageStorage control API
        -> PersistentStorageScheduler
           -> NorFlashDevice
              -> StorageSpiBus
```

The coordinator owns update-session policy and lifecycle only. It does not
consume CAN/UART bytes, process cryptography, call the NOR driver, or advance
storage media work. `PersistentStorageScheduler` remains the single high-level
owner that calls `StagedImageStorage_Process()` after safe outputs have been
enforced.

## Public API

`FirmwareUpdateCoordinator_Init()` stores a fixed callback/context and timeout.
`Open()` supplies the complete staged manifest, selected alternate slot,
client, and current tick and returns a nonzero session token. `KeepAlive()`,
`Write()`, `Finalize()`, and `Abort()` require the same client/token pair.
`Process()` observes authorization, timeout, and staged state. `GetSnapshot()`
and string helpers are read-only.

The injected callback is intentionally narrow:

```c
typedef bool (*FirmwareUpdateAuthorizationFunction)(void *context);
```

It reports whether maintenance update is allowed now. It shall not modify
state. The current NUCLEO adapter always returns false because no approved
service input exists.

## State Machine

```text
DISABLED --valid init--> IDLE
IDLE --authorized Open--> PREPARING
PREPARING --erase complete--> READY_FOR_DATA
READY_FOR_DATA --accepted Write--> WRITING
WRITING --page program complete--> READY_FOR_DATA
READY_FOR_DATA --complete Finalize--> FINALIZING
FINALIZING --commit success--> COMPLETE
any pre-finalize active state --Abort/timeout/auth loss--> ABORTING
ABORTING --staged idle--> IDLE
active state --media/CRC/recovery failure--> FAILED
COMPLETE/FAILED --valid new Open and staged idle--> PREPARING
```

Ownership is invalidated immediately when abort, timeout, authorization loss,
success, or failure is declared. `ABORTING` can therefore finish only the
already-owned low-level operation and cannot accept another caller command.
Finalize is a deliberate one-way boundary: after staged storage accepts it,
the coordinator does not request abort because interrupting the commit phase
could turn a verified complete candidate into ambiguous policy.

## Data and Token Handling

The caller manifest is copied by `StagedImageStorage_StartPrepare()`. Image
chunks are copied by `StagedImageStorage_StartWrite()` and remain limited by
its 256-byte/page-boundary contract. The coordinator retains no image payload.

An eight-bit monotonic token generator skips zero. Token wrap is permitted;
tokens provide stale-session discrimination and exclusive coordination only.
They do not authenticate a sender. A future wire transport must combine
client/token checking with physical authorization and signed-image validation.

## Call Flow

Open:

```text
transport validates its frame/descriptor
  -> Coordinator checks init/client/slot/authorization/no active session
  -> Coordinator reads cached staged snapshot
  -> StagedImageStorage_StartPrepare()
  -> token/session becomes active only after acceptance
```

Write:

```text
transport supplies client/token/offset/chunk
  -> Coordinator verifies owner, authorization, and READY_FOR_DATA
  -> StagedImageStorage_StartWrite() copies chunk
  -> activity timestamp refreshes only on acceptance
  -> main loop later advances storage through scheduler
```

Timeout or authorization loss:

```text
Coordinator_Process()
  -> invalidate client/token immediately
  -> StagedImageStorage_RequestAbort()
  -> ABORTING until staged layer reports IDLE/ABORTED
```

## Initialization and Main-Loop Order

1. Initialize SPI bus, NOR device, and staged-image storage.
2. Initialize the coordinator with the target authorization callback.
3. Initialize future update transport.
4. In each main-loop iteration, enforce digital/PWM output policy first.
5. Call coordinator Process with the current tick.
6. Call `PersistentStorageScheduler_Process()` to advance at most one storage
   owner operation.

Observing before the scheduler lets a newly expired session prevent the next
erase/program operation from starting. Completion is observed on the following
bounded loop iteration.

## Error Mapping

The coordinator keeps its own stable result enum for invalid configuration,
unauthorized, not ready, busy, invalid session, invalid argument, timeout,
authorization loss, aborted, CRC failure, media failure, recovery conflict,
and internal inconsistency. Staged results are mapped explicitly; raw enum
values are never assumed equivalent.

Failure is fail-closed. The coordinator never retries a modifying operation
automatically and does not reinitialize media after a failure. Reset or a
later reviewed recovery command is required if staged storage remains FAILED.

## Concurrency and Limits

- Cooperative main-loop calls only; no coordinator ISR API.
- One active session and one staged candidate.
- Fixed state and fixed-size snapshots; no heap.
- Unsigned tick subtraction for wrap-safe inactivity checks.
- Saturating 32-bit counters.
- No CAN FIFO ownership change; `CanDispatcher` remains the only receiver.

## Diagnostics

Startup and UART storage diagnostics show initialization, readiness,
authorization, state, result, token-active flag, client, slot, progress,
timeout, and counters. Reading diagnostics does not call storage or the policy
callback; `authorized_now` is updated by normal coordinator processing.

No target diagnostic opens a session, changes authorization, writes a chunk,
finalizes a candidate, enters RUNNING, clears a fault, or drives output.

## Rejected Alternatives

- Firmware data in normal CAN 1.0 command frames: rejected because the frozen
  protocol explicitly separates boot/update traffic.
- Using `0x600` through `0x67F` in the application: rejected because that range
  is reserved for the future bootloader owner.
- Treating the session token as security: rejected; it has only coordination
  value.
- Allowing update without a physical policy callback: rejected because a
  compromised field bus could erase candidate storage repeatedly.
- Advancing NOR from the coordinator: rejected because it would create a
  second storage scheduler and could delay safety work.
- Aborting after finalize begins: rejected because the commit boundary must be
  deterministic and power-loss recovery belongs to the staged format.
