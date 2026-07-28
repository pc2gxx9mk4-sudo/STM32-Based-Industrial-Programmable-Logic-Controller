# CAN Update Host Client Design

## Architecture Position

The tool is a host-side peer of `CanUpdateTransport`; it is not linked into the
STM32 image. The core protocol engine depends on a two-method CAN adapter so
tests can use a deterministic fake bus while deployments can use `python-can`.

```text
descriptor + image -> bundle validator -> UpdateBundle
                                           |
CLI -> UpdateClient -> CanAdapter -> external CAN interface -> application
          |                |
       progress         python-can
```

## Source Layout

```text
tools/can_update/
  can_update.py
  industrial_can_update/
    __init__.py
    bundle.py
    client.py
    protocol.py
    python_can_adapter.py
  tests/
    test_bundle.py
    test_client.py
    test_cli.py
```

The package has no import-time `python-can` dependency. Only `transfer` loads
the optional adapter.

## Offline Bundle

The exact file layout is defined in `docs/protocols/update-bundle.md`.
`bundle.py` parses descriptor fields explicitly, validates exact sizes, CRC32,
SHA-256, semantic limits, and non-placeholder signing metadata, and then
returns immutable data objects. Its validation is structural and digest-based,
not a signature trust decision.

## Public Host APIs

- `Descriptor.parse(bytes) -> Descriptor`
- `UpdateBundle.create(descriptor_bytes, image_bytes) -> UpdateBundle`
- `UpdateBundle.from_bytes(bytes) -> UpdateBundle`
- `UpdateBundle.to_bytes() -> bytes`
- `UpdateClient(adapter, configuration, progress=None)`
- `UpdateClient.transfer(bundle, slot) -> TransferReport`

The adapter exchanges immutable `CanFrame` values. The client owns sequence,
session token, retransmission, correlation, and the transfer state.

## Transfer State Machine

```text
VALIDATE -> BEGIN -> DESCRIPTOR -> OPEN -> PREPARING
  -> IMAGE -> FINALIZE -> FINALIZING -> COMPLETE
                    \-> ABORTING -> FAILED
```

Each request has one outstanding frame. Timeout retransmits that exact value.
Control responses correlate sequence and opcode. Data responses correlate the
low received-index byte and require `next_expected == sent_index + 1`; this
full next value disambiguates index-low-byte wrap. Responses from unrelated
CAN IDs or stale legal responses are ignored until the bounded request timeout.
Malformed responses on the expected response ID fail closed.

OPEN may return OK while target media erase continues. GET_STATUS polls until
READY_FOR_IMAGE. Image data is sent only then. When a page flush makes the
target WRITING, GET_STATUS is polled before the next block. FINALIZE is sent
only in READY_TO_FINALIZE and is followed by polling until COMPLETE.

## Timing and Retry Policy

Defaults:

- response timeout: 250 ms;
- request retries: 3 retransmissions after the initial request;
- busy poll interval: 50 ms;
- overall deadline: 30 minutes;
- keepalive interval: 2,000 ms.

All values are validated. A monotonic clock and sleep function are injected in
tests. KEEPALIVE uses the active token during PREPARING/READY/WRITING waits and
is never sent after FINALIZE because the target finalization boundary already
owns completion. The configured response-timeout/retry window may not exceed
four seconds, preserving margin before the target's five-second inactivity
timeout.

## Abort and Error Handling

Before OPEN there is no session to abort. After a token is issued, deadline,
retry exhaustion, interrupt, local adapter failure, or response validation
failure causes one best-effort ABORT using a new control sequence and the same
token. Its response wait is capped at one response timeout with no retry. The
original error remains primary. Target UNAUTHORIZED, INVALID_SESSION,
STORAGE_FAILURE, FAILED, or TIMEOUT is never overridden.

## CLI

- `bundle`: validate a descriptor/image pair and atomically write one bundle;
- `inspect`: validate and print fields as text or JSON;
- `transfer`: validate first, require `--maintenance-authorized`, then open the
  optional CAN backend and run the state machine.

Files are written through a temporary sibling and `os.replace`; existing
outputs require `--force`. Exit code zero means only that the requested offline
operation succeeded or the target reported COMPLETE.

## Concurrency and Resource Limits

The command is single-threaded and permits one outstanding CAN request. It has
no receive thread, sliding window, or unbounded queue. Loading a maximum image
uses less than approximately 1.1 MiB for input plus serialized output during
bundle creation, acceptable for the engineering host. The target memory budget
is unchanged.

## Diagnostics

Progress events contain phase, accepted image bytes, total bytes, retry count,
and current target state. They never include image content or signing secrets.
JSON inspection emits descriptor metadata, computed digest values, and a clear
`signature_verified: false` field.

## Rejected Alternatives

- A sliding window was rejected because target protocol 1.0 is stop-and-wait.
- Embedding a private signing key was rejected to separate build signing from
  field download and avoid misleading trust claims.
- Automatically choosing a slot was rejected because current status frames do
  not expose both slot generations.
- Linux-only raw SocketCAN code was rejected; a small optional `python-can`
  adapter supports multiple engineering interfaces without coupling the core.

## Initialization and Shutdown Order

1. Parse CLI and validate timing ranges.
2. Read and fully validate the bundle.
3. Require explicit maintenance-authorization acknowledgement.
4. Import and open the requested CAN backend with an exact response filter.
5. Run one transfer.
6. Best-effort abort on an active-session failure.
7. Shutdown the adapter in `finally`.
