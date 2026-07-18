# 32 KiB F-RAM Memory Map

## Status

Status: FORMAT VERSION 1 FROZEN

Device: Infineon `CY15B256Q-SXE`

Address range: `0x0000-0x7FFF`

All multibyte integers in this map use little-endian encoding. Addresses are
F-RAM byte offsets, not MCU addresses.

## Top-Level Allocation

| Start | End | Size | Owner | Status |
|---:|---:|---:|---|---|
| `0x0000` | `0x00FF` | 256 B | Configuration slot A | Implemented in this feature |
| `0x0100` | `0x01FF` | 256 B | Configuration slot B | Implemented in this feature |
| `0x0200` | `0x03FF` | 512 B | Configuration format expansion | Reserved |
| `0x0400` | `0x07FF` | 1 KiB | Persistent counters/journal | Reserved |
| `0x0800` | `0x0EFF` | 1.75 KiB | Reset/storage health metadata | Reserved |
| `0x0F00` | `0x0FFF` | 256 B | Destructive storage HIL scratch | Reserved for HIL only |
| `0x1000` | `0x7FFF` | 28 KiB | Persistent fault-history journal | Reserved |

Code shall not use a reserved range until its own versioned format,
requirements, recovery rules, and tests are approved.

## Configuration Slot Format

Each slot is exactly 256 bytes.

| Offset | Size | Field | Encoding / required value |
|---:|---:|---|---|
| `0x00` | 4 | magic | `0x47464349` (`49 43 46 47`, `ICFG`) |
| `0x04` | 2 | media format version | `0x0001` |
| `0x06` | 2 | header length | `0x0018` (24 bytes) |
| `0x08` | 4 | generation | unsigned modulo-32-bit serial number |
| `0x0C` | 2 | application schema version | nonzero, caller-owned |
| `0x0E` | 2 | payload length | 1-192 bytes |
| `0x10` | 4 | payload CRC32 | CRC-32/ISO-HDLC over payload bytes |
| `0x14` | 4 | header CRC32 | CRC-32/ISO-HDLC over offsets `0x00-0x13` |
| `0x18` | 192 | payload area | first `payload length` bytes are meaningful |
| `0xD8` | 36 | unused slot tail | ignored in format 1; writer does not depend on value |
| `0xFC` | 4 | commit marker | `0xA55AC33C` only after verification |

The invalid commit marker is `0x00000000`. Every marker byte in the valid
value is nonzero, so a partially transmitted marker written over the invalid
value cannot equal the complete valid marker.

## CRC Definition

Both CRC fields use CRC-32/ISO-HDLC:

```text
reflected polynomial: 0xEDB88320
initial value:        0xFFFFFFFF
final XOR:            0xFFFFFFFF
check("123456789"):   0xCBF43926
```

The header CRC includes the payload CRC but excludes the header CRC field and
all bytes after offset `0x13`.

## Generation Ordering

For generations `a` and `b`, `a` is newer when unsigned `(a - b)` is nonzero
and less than `0x80000000`. A difference of exactly `0x80000000` is ambiguous
and shall be rejected. Equal generations require identical schema, length, and
payload; otherwise they are a conflict.

## Commit and Recovery Rules

The writer always updates the inactive/older slot. It invalidates that slot's
marker, writes and verifies header/payload, then writes the valid marker last.
It retains the previous slot as a recovery copy.

The reader first requires a valid commit marker, then validates every format
field, header CRC, and payload CRC. A corrupt or interrupted newer candidate is
ignored in favor of an older fully valid record. A structurally valid newer
record with an unsupported schema is reported as a schema mismatch, not
silently skipped.

## Format Change Rule

Changing any offset, size, magic, CRC coverage, commit value, ordering rule, or
meaning of an implemented range requires a reviewed media-format migration.
Changing application payload fields requires a new nonzero schema version.
Firmware version and CAN protocol version do not encode this media format.
