# Recovery Image Media Format 1.0

## NOR Allocation

| Region | Address | Length |
|---|---:|---:|
| Staging slot A | `0x000000–0x07FFFF` | 512 KiB |
| Staging slot B | `0x080000–0x0FFFFF` | 512 KiB |
| Confirmed recovery slot | `0x100000–0x17FFFF` | 512 KiB |
| Unallocated/product expansion | `0x180000–0xFFFFFF` | 14.5 MiB |

The recovery manifest occupies the first 256 bytes of the slot. Bytes
`0x100100–0x100FFF` remain erased/reserved. Image byte zero is at `0x101000`.
The maximum image is 458,752 bytes, so its exclusive end is `0x171000`.

## Manifest Layout

All multi-byte fields are little-endian. Bytes 128–247 are zero. CRC is
CRC-32/ISO-HDLC over bytes 0–247. Bytes 0–251 are written/read back before the
commit marker is programmed separately.

| Offset | Length | Field |
|---:|---:|---|
| 0 | 4 | Magic ASCII `RCV1` |
| 4 | 2 | Format version = 1 |
| 6 | 2 | Record length = 256 |
| 8 | 4 | Recovery generation copied from source descriptor generation |
| 12 | 1 | Signature algorithm; 1 = Ed25519 |
| 13 | 1 | Signing key ID |
| 14 | 2 | Reserved zero |
| 16 | 4 | Monotonic firmware release counter |
| 20 | 4 | Product target ID |
| 24 | 4 | Image length |
| 28 | 4 | Image CRC32 |
| 32 | 32 | Image SHA-256 |
| 64 | 64 | Ed25519 signature over signed-image policy 1.0 canonical message |
| 128 | 120 | Reserved zero |
| 248 | 4 | Manifest CRC32 |
| 252 | 4 | Commit marker ASCII `CMIT` |

## Commit and Recovery Rules

1. The current internal image and its descriptor are authenticated first.
2. Erase the recovery manifest sector, making the old commit invalid.
3. Erase only image sectors required by the exact image length.
4. Copy sequential page-bounded chunks from internal Flash.
5. Compare source CRC32/SHA-256 with the signed descriptor.
6. Write and read back bytes 0–251.
7. Write and read back `CMIT`.
8. Re-read and independently authenticate recovery bytes.
9. Only then store boot metadata with `recovery_available=true`.

Power loss before step 7 leaves recovery invalid while the internal confirmed
image is still authoritative. No internal application erase is permitted until
step 9 has completed durably.
