# Staged Image Storage Layout

## Decision Status

Status: APPROVED FOR SOFTWARE FORMAT VERSION 1; PHYSICAL NOR HIL PENDING

Decision date: 2026-07-18

## Decision

Reserve two independent 512 KiB slots at the start of the 16 MiB
`W25Q128JVSIQ`. Each slot owns one 4 KiB manifest sector followed by a maximum
520,192-byte image area. The remaining 15 MiB stays reserved for future
recovery evidence or a reviewed product expansion.

| Region | Start | End inclusive | Size |
|---|---:|---:|---:|
| Slot A manifest sector | `0x000000` | `0x000FFF` | 4 KiB |
| Slot A image | `0x001000` | `0x07FFFF` | 520,192 bytes |
| Slot B manifest sector | `0x080000` | `0x080FFF` | 4 KiB |
| Slot B image | `0x081000` | `0x0FFFFF` | 520,192 bytes |
| Reserved | `0x100000` | `0xFFFFFF` | 15 MiB |

The slot size is independent of the final internal-Flash boot/application
partition. A later bootloader shall impose its smaller application-capacity
limit before programming internal Flash.

## Manifest Page Format

The first 256 bytes of each manifest sector contain one explicitly serialized
version-1 record. Unused bytes are `0xFF`.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | ASCII magic `SIM1` |
| 4 | 2 | Format version, little-endian, value 1 |
| 6 | 2 | Record length, little-endian, value 256 |
| 8 | 1 | Slot identifier, 0 or 1 |
| 9 | 1 | Signature algorithm identifier, opaque to this module |
| 10 | 1 | Signing-key identifier, opaque to this module |
| 11 | 1 | Reserved, `0xFF` |
| 12 | 4 | Serial generation, little-endian |
| 16 | 4 | Monotonic firmware version, little-endian |
| 20 | 4 | Product target identifier, little-endian |
| 24 | 4 | Image length, little-endian |
| 28 | 4 | Image CRC32, little-endian |
| 32 | 32 | Declared SHA-256 digest, opaque until authenticated |
| 64 | 64 | Declared signature, opaque until authenticated |
| 128 | 120 | Reserved, all `0xFF` |
| 248 | 4 | Metadata CRC32 over bytes 0-247 |
| 252 | 4 | Commit marker `CMIT` |

The record is not a C structure and shall never be persisted with `memcpy()`
from a structure. All multibyte fields are explicitly little-endian.

## Power-Loss Rule

Preparation erases the target manifest sector before erasing its image area.
Finalization writes bytes 0-251 with the commit bytes still erased, verifies
them through the NOR driver, and programs `CMIT` in a separate operation.
Only a record with valid magic, format, reserved fields, metadata CRC, and
commit marker is a manifest-valid slot.

Manifest validity means only that the stored description was committed. It
does not prove image CRC, SHA-256, signature authenticity, compatibility, or
boot eligibility. Those checks belong to the update verifier and bootloader.

## Slot Preservation Rule

When one or two manifest-valid slots exist, the newest valid generation is
preserved. A new preparation request may target only the other slot. If both
valid generations are equal or differ by exactly half the 32-bit serial range,
recovery is ambiguous and storage is fail-closed.

## Rejected Alternatives

- One staged slot: rejected because preparation would destroy the only
  committed recovery candidate before a replacement is valid.
- Manifest overwrite without sector erase: rejected because NOR cannot restore
  programmed zero bits and would create unsafe state-dependent updates.
- Marking validity before image completion: rejected because interruption
  could expose a partial image as a candidate.
- Computing authenticity inside the storage module: rejected because storage,
  cryptographic policy, internal-Flash programming, and boot selection require
  separate ownership and tests.
- Allocating all 16 MiB now: rejected because recovery and product-expansion
  requirements are not frozen.
