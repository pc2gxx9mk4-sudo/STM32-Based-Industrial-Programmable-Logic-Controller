# CAN Update Transport Design

## Architecture Position

```text
bxCAN RX FIFO
  -> CanService
  -> CanDispatcher (sole consumer)
  -> CanFirmwareUpdateTransport
     -> FirmwareUpdateCoordinator
        -> StagedImageStorage
           -> PersistentStorageScheduler

CanFirmwareUpdateTransport response queue
  -> CanService_Send
```

Normal CAN control, telemetry, and diagnostics retain their existing handlers.
Update request IDs do not overlap them. Returned update responses in internal
loopback are observed by the same handler but never enter request processing.

## Ownership and Public API

The transport owns descriptor bytes, one image-page buffer, block indices,
duplicate caches, and a four-frame response queue. It exposes Init, HandleFrame,
Process, readiness, snapshot, and string helpers. It never reads the CAN FIFO,
accesses NOR/SPI, or changes outputs/state-machine/fault state.

`CanService` owns three exact normal-mode receive IDs through one 16-bit ID-list
filter bank. Loopback continues to use its accept-all test filter. The service
configuration contains exactly three unique standard IDs, keeping filter
policy explicit and testable.

## Descriptor Lifecycle

BEGIN_DESCRIPTOR validates cached coordinator readiness/authorization, client,
slot, format, and reserved fields, then clears the fixed descriptor context.
Token-zero data blocks fill four bytes at a time. The final 114-byte descriptor
uses only bytes 4 and 5 of block 28; bytes 6 and 7 must be zero.

After block 28 the state becomes DESCRIPTOR_READY. OPEN checks the same client,
parses fixed offsets with little-endian helpers, validates nonzero signature
algorithm/key/firmware/target and the image length range, then calls coordinator
Open. The descriptor buffer may be cleared after the coordinator/staged layer
has copied the manifest.

## Image Buffering

Image block indices restart at zero and carry four bytes. `image_bytes_received`
counts accepted transfer bytes, including bytes currently in the page buffer.
The transport requires zero padding after the declared final byte.

At 256 bytes or end-of-image, the transport calls coordinator Write. That call
copies the page before returning. The transport then clears its page buffer and
enters WRITING until coordinator state returns READY_FOR_DATA. No next block is
accepted while WRITING. This makes one response queue plus one page buffer the
complete rate-control boundary.

An OK data ACK is acceptance, not power-loss durability. Restart recovery
rejects the uncommitted candidate, so version 1.0 restarts at descriptor block
zero after reset.

## Duplicate Handling

Before executing a control request, the handler compares client/sequence and
all eight bytes against one cached request. Exact duplicates enqueue the exact
cached response. Same client/sequence with different bytes enqueue conflict.
The cache is updated only after the original response is successfully queued.

The data cache retains the latest accepted block and ACK. Exact replay is
idempotent. Same token/index with different payload is a conflict. Other
unexpected indices return OUT_OF_ORDER containing the current next index.
These checks occur before buffer or coordinator mutation.

## Response Queue and Call Flow

The handler first verifies that a response queue slot exists. If none exists,
it increments `queue_full_drops` and returns claimed without mutation. A later
master retry is processed normally.

```text
HandleFrame(request)
  -> ID/type/DLC validation
  -> queue-capacity check
  -> duplicate/conflict check
  -> field/state validation
  -> bounded descriptor/buffer/coordinator action
  -> build and enqueue one response

Process()
  -> attempt one queued CanService_Send
  -> retain head on mailbox/error failure
  -> observe cached coordinator snapshot
  -> advance transport state only; no storage Process call
```

## State Mapping

Local RECEIVING_DESCRIPTOR and DESCRIPTOR_READY precede coordinator ownership.
After OPEN, coordinator PREPARING/READY_FOR_DATA/WRITING/FINALIZING/ABORTING/
COMPLETE/FAILED map explicitly to transport states. READY_FOR_DATA maps to
READY_FOR_IMAGE, RECEIVING_IMAGE, or READY_TO_FINALIZE depending on accepted
byte count. An explicit descriptor abort clears immediately. An active abort
uses coordinator Abort and remains ABORTING until observed complete.

Coordinator timeout or authorization loss maps to FAILED and clears token,
descriptor, page, and duplicate data state. A bus-off event invalidates the
coordinator through existing CAN safety integration; the transport observes
the resulting inactive/failed coordinator and does not resume implicitly.

## Initialization and Main-Loop Order

1. Initialize staged storage and update coordinator.
2. Initialize CanService with exact control/update request IDs.
3. Initialize normal CAN protocol and telemetry.
4. Initialize update transport.
5. Initialize CanDispatcher after all handlers are ready.
6. Each loop: CanService, Dispatcher, diagnostics, normal response, update
   response/state observation, telemetry, UART, safe outputs, coordinator,
   persistence scheduler, indicators, watchdog.

The coordinator Process runs after safe outputs and before the storage
scheduler. Transport state observation can lag by one bounded loop, which does
not permit additional data because coordinator calls enforce their own state.

## Diagnostics and Target Safety

UART `e` adds cached transport state, result, client/token, descriptor/image
progress, queue, duplicate/conflict/drop, TX, and response-observation counts.
There is no UART command to authorize or begin an update.

On the current NUCLEO the coordinator callback is permanently false and NOR is
absent. Update requests can therefore return only read-only rejection/status;
the target test does not inject them automatically. Raw loopback remains the
only automatic CAN transmit test.

## Resource and Concurrency Limits

- 114-byte descriptor buffer;
- 256-byte image page buffer;
- four 8-byte response frames;
- one control cache and one data cache;
- no heap, delay, ISR logic, unbounded queue, or CAN RX competition;
- one received frame and at most one response transmit attempt per loop.

## Rejected Alternatives

- Normal CAN 1.0 opcodes: violates frozen protocol separation.
- Bootloader range in application: violates reserved ownership.
- Accept-all normal filter: unnecessary bus/CPU exposure.
- Four-byte writes directly to NOR: excessive program/verify operations.
- Sliding window: requires larger retransmission state and more complex
  power-loss semantics.
- ACK only after physical durability: would couple wire timing directly to
  slow erase/program operations and still not provide reset resume.
- Dynamic descriptor/image storage: violates no-heap policy.
