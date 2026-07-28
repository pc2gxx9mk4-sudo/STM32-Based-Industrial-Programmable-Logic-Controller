# Boot Metadata Media Format 1.0

## F-RAM Allocation

| Region | Address | Length | Owner |
|---|---:|---:|---|
| Configuration A/B | `0x0000–0x01FF` | 512 | PersistentConfiguration |
| Reserved | `0x0200–0x03FF` | 512 | Unallocated |
| Operating counters | `0x0400–0x07FF` | 1,024 | PersistentOperatingCounters |
| Boot metadata journal | `0x0800–0x0BFF` | 1,024 | BootMetadataStore |
| Reserved | `0x0C00–0x0FFF` | 1,024 | Unallocated |
| Fault journal | `0x1000–0x7FFF` | 28,672 | PersistentFaultHistory |

The boot journal contains eight 128-byte records. Record `n` begins at
`0x0800 + n * 128`.

## Record Layout

All multi-byte values are little-endian. Reserved bytes are zero. The CRC is
CRC-32/ISO-HDLC over bytes 0–119. Bytes 0–123 are the body. The commit marker
is written in a separate final operation.

| Offset | Length | Field |
|---:|---:|---|
| 0 | 4 | Magic ASCII `BMT1` |
| 4 | 2 | Media format version = 1 |
| 6 | 2 | Record length = 128 |
| 8 | 4 | Modulo-32-bit generation |
| 12 | 1 | State |
| 13 | 1 | Recorded trial attempts |
| 14 | 1 | Maximum trial attempts = 3 |
| 15 | 1 | Flags; bit 0 = verified confirmed recovery present |
| 16 | 1 | Candidate staged slot: 0=A, 1=B, `0xFF`=none |
| 17 | 3 | Reserved zero |
| 20 | 4 | Product target ID |
| 24 | 4 | Confirmed release counter |
| 28 | 4 | Active internal release counter |
| 32 | 4 | Candidate staged generation |
| 36 | 4 | Candidate release counter |
| 40 | 4 | Confirmed image length |
| 44 | 4 | Confirmed image CRC32 |
| 48 | 32 | Confirmed image SHA-256 |
| 80 | 4 | Candidate image length |
| 84 | 4 | Candidate image CRC32 |
| 88 | 32 | Candidate image SHA-256 |
| 120 | 4 | Record CRC32 |
| 124 | 4 | Commit marker ASCII `CMIT` |

## State Values

| Value | State | Meaning |
|---:|---|---|
| 1 | CONFIRMED | Active internal image is the confirmed image |
| 2 | INSTALL_PENDING | Authenticated candidate is bound; internal image is untouched |
| 3 | INSTALLING | Confirmed recovery was verified; internal image may be partial |
| 4 | TRIAL | Candidate is installed; confirmation is pending |
| 5 | ROLLBACK_PENDING | Confirmed recovery must be restored before normal boot |
| 6 | RECOVERY_REQUIRED | No normal boot/install action is authorized |

Values zero and 7–255 are invalid on media.

## Semantic Profiles

CONFIRMED requires a valid confirmed identity, active version equal to the
confirmed version, zero attempts, no candidate, slot `0xFF`, and no recovery
flag.

INSTALL_PENDING requires a valid confirmed identity, active equal to
confirmed, a valid strictly newer candidate, slot A/B, zero attempts, and no
recovery flag.

INSTALLING requires the same identities as INSTALL_PENDING plus the verified
recovery flag. Active version remains confirmed until installation completion
is durably recorded.

TRIAL requires both identities, active equal to candidate, a verified recovery,
and attempts from zero through three.

ROLLBACK_PENDING retains both identities and verified recovery. Active may be
the candidate; the executor shall not jump to it.

RECOVERY_REQUIRED preserves diagnostic identity fields where possible but
never selects a normal boot action.

## Store Order

1. Select the record after the current newest record.
2. Write four zero bytes at commit offset 124.
3. Write bytes 0–123.
4. Read and compare bytes 0–123.
5. Write `CMIT` at offset 124.
6. Read and compare the commit marker.
7. Only then update the cached active generation/record.

Power loss before step 5 leaves the new target uncommitted. Power loss after
step 5 leaves a complete CRC-valid new record. The prior record is not modified
by the transaction.
