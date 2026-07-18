# Industrial Controller Update Bundle 1.0

## Purpose

The bundle is an offline container used by host tools. It is not sent as one
CAN frame and is not the staged NOR manifest. It combines the frozen 114-byte
CAN descriptor with exactly the image bytes described by that descriptor.

All multi-byte values are unsigned little-endian. No C/Python object layout is
serialized implicitly.

## File Layout

| Offset | Length | Field |
|---:|---:|---|
| 0 | 4 | ASCII magic `ICUP` |
| 4 | 1 | Bundle format version, `0x01` |
| 5 | 1 | Reserved, must be zero |
| 6 | 2 | Descriptor length, exactly 114 |
| 8 | 4 | Image length, 1 through 520,192 |
| 12 | 4 | CRC32 of descriptor bytes followed by image bytes |
| 16 | 114 | Descriptor from CAN staging protocol 1.0 |
| 130 | image length | Raw firmware image |

The file has no padding or trailing bytes. CRC32 uses the reflected polynomial
`0xEDB88320`, initial value `0xFFFFFFFF`, and final XOR `0xFFFFFFFF`, matching
the standard zlib/IEEE CRC32 result.

## Structural Validation

A valid parser shall verify:

1. exact magic, version, reserved byte, and descriptor length;
2. exact total file length with no truncation or trailing data;
3. bundle payload CRC32;
4. descriptor image length equals the bundle header length;
5. descriptor image CRC32 equals CRC32 of the image;
6. descriptor SHA-256 equals SHA-256 of the image;
7. signature algorithm and key ID are nonzero and signature is not all zero;
8. image length and four-byte block arithmetic are within protocol limits.

Passing these checks does not verify the descriptor signature and does not
make the image boot-eligible. That decision belongs to target cryptographic
and boot policy modules.

