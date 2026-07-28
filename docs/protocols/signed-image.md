# Signed Image Policy 1.0

## Security Claim

A candidate is authentic only when all of the following succeed against the
same committed slot while a storage read lease is held:

1. descriptor semantics and target ID are accepted;
2. the signing-key ID resolves to one enabled immutable public key;
3. the Ed25519 signature over the canonical message verifies;
4. a complete NOR rescan reproduces both declared image CRC32 and SHA-256.

Authentication does not perform anti-rollback, select a slot for boot, program
internal Flash, confirm a boot, or prove functional safety.

## Algorithm Identifier

| Value | Meaning |
|---:|---|
| `0x00` | Invalid/unset |
| `0x01` | Ed25519 as specified by RFC 8032, pure mode |
| `0x02`–`0xFF` | Reserved; reject in policy 1.0 |

Signature algorithm `0x01` uses a 32-byte public key and a 64-byte signature.
Key identifiers `0x01` through `0xFE` are allowed. `0x00` is invalid and
`0xFF` is reserved for an explicitly untrusted/unprovisioned marker.

## Canonical Signed Message

The signed message is exactly 66 bytes:

| Offset | Length | Field |
|---:|---:|---|
| 0 | 12 | ASCII `ICUP-SIGN-V1` |
| 12 | 4 | Zero domain-separator padding |
| 16 | 1 | Signature algorithm (`0x01`) |
| 17 | 1 | Signing-key ID |
| 18 | 4 | Monotonic firmware version, little-endian |
| 22 | 4 | Product target ID, little-endian |
| 26 | 4 | Image length, little-endian |
| 30 | 4 | IEEE CRC32 of image, little-endian |
| 34 | 32 | SHA-256 of image |

Bytes 16–65 are therefore exactly descriptor bytes 0–49 from
`docs/protocols/can-firmware-update.md`. Descriptor signature bytes 50–113,
slot, storage generation, commit marker, and transport fields are not part of
the message. Slot/generation are storage properties; boot policy must apply
anti-rollback separately.

## Hash and CRC Definitions

- SHA-256 follows NIST FIPS 180-4.
- CRC32 uses reflected polynomial `0xEDB88320`, initial value `0xFFFFFFFF`,
  and final XOR `0xFFFFFFFF`, matching IEEE/zlib CRC32.
- Ed25519 follows RFC 8032 pure Ed25519 with an empty RFC context. The
  66-byte canonical message is passed directly to the Ed25519 API; it is not
  pre-hashed into Ed25519ph.

## Key Provisioning

Firmware contains public keys only. Private keys shall never be committed,
compiled, logged, transmitted to the controller, or stored in the update
bundle. The checked-in default trust store contains zero keys and therefore
fails closed. A product build must provision at least one reviewed public key
and record its ID and SHA-256 fingerprint.

Duplicate key IDs, zero/all-`0xFF` public keys, unsupported algorithms, or more
than four provisioned keys invalidate the complete trust-store configuration.
Key removal/revocation and production key ceremony remain release-process
activities, not CAN commands.

## Implementation Baseline

Target Ed25519 verification uses the optional Ed25519 implementation from
Monocypher 4.0.3. The official release archive SHA-512 is:

```text
40904ada5c7ee4f7741733e38b69a30a4b0561cbffba5ffe7c2dce16136d540251ec0d9056ff606510d3b5b708fb8a40db7e0870d4a0b2dc17ba2bfb880f8965
```

Version 4.0.3 is required because it fixes the EdDSA/Ed25519 timing issue
reported for 4.0.2 and earlier. The vendored source remains unmodified and
retains its BSD-2-Clause OR CC0-1.0 license. Upstream references:

- <https://monocypher.org/download/>
- <https://monocypher.org/bugs>
- <https://monocypher.org/manual/ed25519>
- <https://www.rfc-editor.org/rfc/rfc8032>
- <https://csrc.nist.gov/pubs/fips/180-4/upd1/final>

