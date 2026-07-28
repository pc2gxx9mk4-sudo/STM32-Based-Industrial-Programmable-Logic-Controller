# 32 KiB F-RAM Memory Map

## Status

Status: CONFIGURATION, OPERATING-COUNTER, AND FAULT-JOURNAL FORMAT VERSION 1 FROZEN

Device: approved 32 KiB `FM25V02A-G` procurement baseline or
`CY15B256Q-SXE` alternate

Address range: `0x0000-0x7FFF`

All multibyte integers in this map use little-endian encoding. Addresses are
F-RAM byte offsets, not MCU addresses.

## Top-Level Allocation

| Start | End | Size | Owner | Status |
|---:|---:|---:|---|---|
| `0x0000` | `0x00FF` | 256 B | Configuration slot A | Implemented in this feature |
| `0x0100` | `0x01FF` | 256 B | Configuration slot B | Implemented in this feature |
| `0x0200` | `0x03FF` | 512 B | Configuration format expansion | Reserved |
| `0x0400` | `0x07FF` | 1 KiB | Persistent operating counters | Format v1 frozen for implementation |
| `0x0800` | `0x0EFF` | 1.75 KiB | Reset/storage health metadata | Reserved |
| `0x0F00` | `0x0FFF` | 256 B | Destructive storage HIL scratch | Reserved for HIL only |
| `0x1000` | `0x7FFF` | 28 KiB | Persistent fault-history journal | Format v1 frozen for implementation |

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

## Persistent Operating Counter Format

The operating-counter area contains eight circular slots of 128 bytes. Slot
zero begins at `0x0400`; slot `n` begins at `0x0400 + (n * 128)`. Slot seven
ends at `0x07FF`.

| Offset | Size | Field | Encoding / required value |
|---:|---:|---|---|
| `0x00` | 4 | magic | `0x544E4349` (`49 43 4E 54`, `ICNT`) |
| `0x04` | 2 | media format version | `0x0001` |
| `0x06` | 2 | record length | `0x0080` (128 bytes) |
| `0x08` | 4 | generation | unsigned modulo-32-bit serial number |
| `0x0C` | 4 | boot count | saturating |
| `0x10` | 8 | accumulated RUN time | milliseconds, saturating |
| `0x18` | 4 | RUN entry count | saturating |
| `0x1C` | 4 | RUN exit count | saturating |
| `0x20` | 4 | interrupted RUN count | saturating |
| `0x24` | 4 | unknown reset count | saturating |
| `0x28` | 4 | power/brownout reset count | saturating |
| `0x2C` | 4 | pin reset count | saturating |
| `0x30` | 4 | software reset count | saturating |
| `0x34` | 4 | independent-watchdog reset count | saturating |
| `0x38` | 4 | multiple reset count | saturating |
| `0x3C` | 1 | last reset cause | explicit format-v1 code 0-5 |
| `0x3D` | 1 | RUNNING at commit | 0 or 1 |
| `0x3E` | 2 | reserved | zero |
| `0x40` | 56 | expansion | zero |
| `0x78` | 4 | record CRC32 | CRC-32/ISO-HDLC over offsets `0x00-0x77` |
| `0x7C` | 4 | commit marker | `0xA75BC43D` only after body verification |

The same unsigned half-range generation rule used by configuration applies.
Equal generations must have byte-identical record bodies; otherwise recovery
is a conflict. Writers rotate to the slot after the newest valid record,
invalidate the target marker, write and verify the body, and commit last.

## Persistent Fault Journal Format

The journal contains 896 circular slots of 32 bytes. Slot zero begins at
`0x1000`; slot `n` begins at `0x1000 + (n * 32)`. Slot 895 ends at `0x7FFF`.

| Offset | Size | Field | Encoding / required value |
|---:|---:|---|---|
| `0x00` | 4 | magic | `0x544C4649` (`49 46 4C 54`, `IFLT`) |
| `0x04` | 2 | media format version | `0x0001` |
| `0x06` | 2 | record length | `0x0020` (32 bytes) |
| `0x08` | 4 | persistent sequence | unsigned modulo-32-bit serial number |
| `0x0C` | 4 | event-bearing boot session | nonzero unsigned modulo-32-bit identifier |
| `0x10` | 4 | uptime timestamp | milliseconds from the source boot |
| `0x14` | 1 | fault code | explicit format-v1 code 1-6 |
| `0x15` | 1 | event code | 1 activated, 2 cleared |
| `0x16` | 1 | state code | 1 STANDBY, 3 FAULT |
| `0x17` | 1 | reserved | zero |
| `0x18` | 4 | record CRC32 | CRC-32/ISO-HDLC over offsets `0x00-0x17` |
| `0x1C` | 4 | commit marker | `0xA65AC33C` only after body verification |

The invalid commit marker is `0x00000000`. Every valid-marker byte is nonzero.
Writers invalidate the target marker, write and verify bytes `0x00-0x1B`, then
write the valid marker last. Readers require the complete marker, all fixed and
semantic fields, and the record CRC before accepting a slot.

The sequence number orders records across event-bearing boots. The boot-session
identifier distinguishes uptime timestamps from different boots but is not a
complete reset count when a boot records no event. Sequence selection uses the
same unsigned half-range rule described above; duplicate or ambiguous valid
sets disable journal writes instead of triggering automatic media repair.
