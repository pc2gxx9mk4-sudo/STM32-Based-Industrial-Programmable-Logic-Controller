# CAN Application Staging Protocol 1.0

## Purpose and Separation

This protocol transfers a signed-image descriptor and candidate bytes into
external NOR while the application is running under physical maintenance
authorization. It is separate from CAN control protocol 1.0 and from the
future bootloader protocol.

- Control protocol version remains `0x10` and its layouts are unchanged.
- This staging protocol independently uses version `0x10`.
- Bootloader identifiers `0x600` through `0x67F` remain reserved and are not
  consumed by application firmware.
- A staged commit is structural only. Signature verification, anti-rollback,
  boot selection, and internal-Flash programming are not performed here.

All multi-byte fields are little-endian. Only classic CAN standard data frames
with DLC 8 are valid.

## Identifier Allocation

Each base reserves 32 node IDs. Node ID 1 is the prototype.

| Direction | Base | Node 1 | Purpose |
|---|---:|---:|---|
| Master to application | `0x300` | `0x301` | Update control request |
| Master to application | `0x320` | `0x321` | Descriptor/image data request |
| Application to master | `0x340` | `0x341` | Control response or data ACK |

## Control Request

| Byte | Field |
|---:|---|
| 0 | Protocol version (`0x10`) |
| 1 | Control sequence |
| 2 | Opcode |
| 3 | Nonzero client ID |
| 4 | Session token; zero before coordinator OPEN |
| 5 | Parameter 0 |
| 6 | Parameter 1 |
| 7 | Parameter 2 |

### Opcodes

| Opcode | Name | Token | Parameters |
|---:|---|---|---|
| `0x01` | BEGIN_DESCRIPTOR | `0` | P0 slot (`0`/`1`), P1 descriptor format (`1`), P2 `0` |
| `0x02` | OPEN | `0` | all zero; descriptor must be complete |
| `0x03` | KEEPALIVE | active | all zero |
| `0x04` | FINALIZE | active | all zero |
| `0x05` | ABORT | zero during descriptor, active afterward | all zero |
| `0x06` | GET_STATUS | zero or active | all zero |

BEGIN_DESCRIPTOR is read-only. OPEN is the first command that may ask the
coordinator to begin media preparation, and therefore rechecks authorization.

## Control Response

| Byte | Field |
|---:|---|
| 0 | Protocol version (`0x10`) |
| 1 | Echoed control sequence |
| 2 | Echoed opcode |
| 3 | Result |
| 4 | Current/new session token, or zero |
| 5 | Transport state |
| 6 | State detail, low byte |
| 7 | State detail, high byte |

State detail is the next descriptor block in descriptor states. In image
states it is the number of image bytes accepted divided by 256, rounded down.
It saturates at `0xFFFF`.

## Data Request

| Byte | Field |
|---:|---|
| 0 | Session token; zero for descriptor data |
| 1 | Block index bits 7:0 |
| 2 | Block index bits 15:8 |
| 3 | Block index bits 23:16 |
| 4–7 | Four payload bytes |

Descriptor blocks are accepted only after BEGIN_DESCRIPTOR and use token zero.
Image blocks require the coordinator token returned by OPEN. Block indices
restart at zero for image data. The master uses stop-and-wait and does not send
the next block until it receives the current ACK.

The final descriptor/image block is zero-padded. Nonzero padding is rejected.
The descriptor needs 29 blocks. A maximum-size image needs 130,048 blocks,
which fits the 24-bit index.

## Data ACK

| Byte | Field |
|---:|---|
| 0 | Protocol version (`0x10`) |
| 1 | Low byte of received block index |
| 2 | DATA_ACK (`0x80`) |
| 3 | Result |
| 4 | Current token, or zero for descriptor |
| 5 | Next expected block bits 7:0 |
| 6 | Next expected block bits 15:8 |
| 7 | Next expected block bits 23:16 |

An OK ACK means that the block was copied into bounded transport/coordinator
memory. It is not a claim of power-loss durability. Only successful FINALIZE
confirms the complete structurally committed candidate. Reset before FINALIZE
requires a fresh transfer.

## Descriptor Format

The descriptor is exactly 114 bytes:

| Offset | Length | Field |
|---:|---:|---|
| 0 | 1 | Signature algorithm, nonzero |
| 1 | 1 | Signing key ID, nonzero |
| 2 | 4 | Firmware version |
| 6 | 4 | Target ID |
| 10 | 4 | Image length, 1 through 520,192 |
| 14 | 4 | Image CRC32 |
| 18 | 32 | Declared SHA-256 digest |
| 50 | 64 | Opaque signature |

The transport decodes explicitly and never casts packed wire bytes to a C
structure. Cryptographic fields remain opaque until the verifier module.

## Transport States

| Value | State |
|---:|---|
| `0x00` | DISABLED |
| `0x01` | IDLE |
| `0x02` | RECEIVING_DESCRIPTOR |
| `0x03` | DESCRIPTOR_READY |
| `0x04` | PREPARING |
| `0x05` | READY_FOR_IMAGE |
| `0x06` | RECEIVING_IMAGE |
| `0x07` | WRITING |
| `0x08` | READY_TO_FINALIZE |
| `0x09` | FINALIZING |
| `0x0A` | ABORTING |
| `0x0B` | COMPLETE |
| `0x0C` | FAILED |

## Results

| Value | Result |
|---:|---|
| `0x00` | OK |
| `0x01` | INVALID_VERSION |
| `0x02` | INVALID_LENGTH |
| `0x03` | UNSUPPORTED_OPCODE |
| `0x04` | INVALID_PARAMETER |
| `0x05` | RESERVED_NONZERO |
| `0x06` | BUSY |
| `0x07` | INVALID_SESSION |
| `0x08` | UNAUTHORIZED |
| `0x09` | NOT_READY |
| `0x0A` | OUT_OF_ORDER |
| `0x0B` | INTERNAL_ERROR |
| `0x0C` | TX_BUSY |
| `0x0D` | TIMEOUT |
| `0x0E` | STORAGE_FAILURE |
| `0x0F` | DUPLICATE_CONFLICT |

## Duplicate and Queue Rules

- An exact duplicate of the latest accepted control request replays the exact
  response without re-executing the command.
- Same client and control sequence with different bytes returns
  DUPLICATE_CONFLICT.
- An exact duplicate of the latest accepted data block replays its ACK.
- The same block index with different payload returns DUPLICATE_CONFLICT.
- Other unexpected indices return OUT_OF_ORDER with the next expected index.
- A request is not executed when the four-entry response queue has no free
  slot. No state changes occur; the master retransmits after its timeout.

## Timing, Flow Control, and Safety

- Stop-and-wait is mandatory; there is no sliding window in version 1.0.
- The transport buffers at most one 256-byte image page and flushes at page or
  end-of-image boundaries.
- During erase/program work, the master polls GET_STATUS or sends KEEPALIVE;
  BUSY is normal and does not imply failure.
- Coordinator inactivity timeout defaults to 5,000 ms.
- Physical maintenance authorization is required at OPEN and throughout all
  pre-finalize work.
- Authorization loss or timeout cooperatively aborts without a commit marker.
- The current NUCLEO adapter is permanently unauthorized.
- Update traffic never enters RUNNING, clears faults, or changes outputs.

At 500 kbit/s, a maximum image needs 130,048 data frames and approximately the
same number of ACKs. Version 1.0 prioritizes bounded memory and deterministic
recovery over throughput. Actual total time must be measured in HIL.
