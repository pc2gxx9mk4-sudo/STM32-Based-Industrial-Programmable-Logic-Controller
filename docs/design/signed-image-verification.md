# Signed Image Verification Design

## Architecture Position

```text
host OpenSSL private key -> signed 114-byte descriptor -> ICUP bundle
                                                      -> CAN staging

StagedImageStorage manifest + read lease
  -> SignedImageVerifier
       -> canonical metadata -> Monocypher Ed25519 check
       -> bounded NOR chunks -> SHA-256 + CRC32
       -> volatile AUTHENTIC result
  -> future BootPolicy (anti-rollback and boot selection)
```

The verifier is read-only. It sits above staged storage/NOR and below future
boot policy. It never participates in CAN framing or storage writes.

## Source Layout and Ownership

```text
firmware/Industrial_Controller/
  security/include/sha256.h
  security/src/sha256.c
  security/third_party/monocypher-4.0.3/
    LICENCE.md
    monocypher.c
    monocypher.h
    monocypher-ed25519.c
    monocypher-ed25519.h
    UPSTREAM.md
  app/include/signed_image_verifier.h
  app/include/firmware_trust_store.h
  app/src/signed_image_verifier.c
  app/src/firmware_trust_store.c
```

Vendored files are copied byte-for-byte from the checksum-verified upstream
archive. Project code wraps the narrow verify API; no private-key or signing
function is called by target application code.

## Trust Configuration

`SignedImageTrustedKey` contains algorithm ID, key ID, and 32-byte public key.
`SignedImageVerifierConfiguration` contains a pointer/count plus the expected
product target ID. Initialization validates the complete set before retaining
the immutable pointer. A bad entry invalidates all keys rather than silently
skipping one.

`FirmwareTrustStore_GetConfiguration()` is the product integration point. The
checked-in function supplies the stable product ID and an empty key set. This
build is operational but update authentication is locked. Production key
provisioning changes only public bytes and key metadata in that source file,
under release review.

## Staged Storage Read Lease

`StagedImageStorage_AcquireReadLease(slot)` succeeds only when storage is ready,
idle, no low-level operation is pending, the selected manifest is valid, and
no lease exists. `StartPrepare()` rejects while leased. The verifier releases
on valid, invalid, failed, or cancelled completion. Snapshot counters expose
lease acquisition, rejection, and release.

The lease prevents application staging code from changing a slot while the
signature and content are checked. It is volatile and is not a lock against
physical flash replacement or a future bootloader; bootloader verification is
required independently.

## Verifier State Machine

```text
DISABLED -> IDLE -> VERIFY_SIGNATURE -> HASHING -> AUTHENTIC
                    |                    |          |
                    +-> REJECTED <-------+          +-> new Start
                    +-> FAILED <---------+
                    +-> CANCELLED
```

Start clears the previous proof, validates the selected cached manifest,
resolves its key, acquires the lease, copies the manifest/generation, and enters
VERIFY_SIGNATURE. One Process call serializes and checks Ed25519. Failure
releases before any image read. Success initializes SHA-256 and CRC32.

Each HASHING Process call obtains the current storage snapshot, verifies that
storage is still ready/idle and the lease remains held, reads at most 256 bytes,
and advances. The final call compares both content digests, wipes transient
buffers, releases the lease, and reports AUTHENTIC or REJECTED.

## SHA-256

The local C11 implementation follows FIPS 180-4 with an explicit context,
64-byte block buffer, 64-bit bit count, big-endian message schedule/output,
fixed 64-round constants, and Init/Update/Final/one-shot APIs. Final wipes the
context. Tests use NIST/RFC vectors, byte-at-a-time updates, boundary lengths,
and one million `a` bytes.

## Canonical Signature

`SignedImageVerifier_BuildMessage()` writes the exact 16-byte domain followed
by fields explicitly in little-endian. It never signs the in-memory C
structure. The target looks up the key by the signed algorithm/key ID before
calling `crypto_ed25519_check()`.

## Host Signer

`sign-descriptor` receives image, firmware version, target ID, key ID, PEM
private-key path, and output path. It validates nonzero/range fields, computes
CRC/SHA, writes prefix bytes, builds the same canonical message, and invokes:

```text
openssl pkeyutl -sign -rawin ...
```

It derives a temporary public PEM with `openssl pkey -pubout`, verifies the
signature using `pkeyutl -verify -pubin -rawin`, requires exactly 64 signature
bytes, writes the descriptor atomically, and removes all temporary message,
signature, and public-key files. Encrypted private keys use `--passphrase-env`
and `-passin env:NAME`; secrets are never command output.

## Initialization and Main-Loop Order

1. NOR and staged storage initialize.
2. Firmware trust configuration is read and verifier initializes.
3. CAN update/coordinator initialize.
4. Main loop services outputs and safety first.
5. `SignedImageVerifier_Process()` executes before storage writes are started;
   the read lease ensures the scheduler cannot begin a modifying operation.
6. UART `e` prints cached verifier status but never starts verification.

## Error Handling

- Invalid trust configuration: DISABLED/INVALID_CONFIGURATION.
- No configured key: IDLE/NO_TRUSTED_KEY and `ready=false`.
- Unknown key/algorithm/target mismatch: REJECTED without NOR read.
- Bad signature: REJECTED without NOR read.
- Read/media/storage state failure: FAILED and lease released.
- CRC or SHA mismatch: REJECTED and no boot claim.
- Cancel: CANCELLED and lease released.

All counters saturate. Snapshot calls are read-only and perform no media or
cryptographic operation.

## Concurrency and ISR Considerations

No API is called from ISR context. The cooperative loop owns verifier state.
The SPI driver remains synchronous per transaction but each verifier step is
limited to one 256-byte read. Ed25519 verification is a single bounded CPU
step; watchdog/output scheduling impact must be measured on target before a
production claim.

## Rejected Alternatives

- Trusting staging CRC alone was rejected because CRC is not authentication.
- Signing only the image digest was rejected because version, target, length,
  algorithm, and key ID must also be authenticated.
- Signing the manifest record was rejected because storage generation/slot and
  commit encoding are intentionally storage-specific.
- Persisting an `authenticated` bit was rejected because it can become stale
  and creates a time-of-check/time-of-use gap.
- Committing a development private key was rejected because any repository
  reader could authorize arbitrary firmware.
- Monocypher 4.0.2 was rejected because upstream reports a fixed signature
  timing issue; 4.0.3 is the minimum accepted baseline.
- Automatic UART verification was rejected because diagnostics must not create
  hidden media traffic or a boot-eligibility side effect.

