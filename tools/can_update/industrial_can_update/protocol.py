"""Wire-level definitions for CAN application staging protocol 1.0."""

from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum

PROTOCOL_VERSION = 0x10
CONTROL_REQUEST_BASE_ID = 0x300
DATA_REQUEST_BASE_ID = 0x320
RESPONSE_BASE_ID = 0x340
FRAME_LENGTH = 8
DESCRIPTOR_LENGTH = 114
DESCRIPTOR_FORMAT = 1
DATA_BYTES_PER_BLOCK = 4
MAX_IMAGE_LENGTH = 520_192
MAX_BLOCK_INDEX = 0xFF_FFFF


class Opcode(IntEnum):
    """Update control opcodes."""

    BEGIN_DESCRIPTOR = 0x01
    OPEN = 0x02
    KEEPALIVE = 0x03
    FINALIZE = 0x04
    ABORT = 0x05
    GET_STATUS = 0x06
    DATA_ACK = 0x80


class Result(IntEnum):
    """Stable target result values."""

    OK = 0x00
    INVALID_VERSION = 0x01
    INVALID_LENGTH = 0x02
    UNSUPPORTED_OPCODE = 0x03
    INVALID_PARAMETER = 0x04
    RESERVED_NONZERO = 0x05
    BUSY = 0x06
    INVALID_SESSION = 0x07
    UNAUTHORIZED = 0x08
    NOT_READY = 0x09
    OUT_OF_ORDER = 0x0A
    INTERNAL_ERROR = 0x0B
    TX_BUSY = 0x0C
    TIMEOUT = 0x0D
    STORAGE_FAILURE = 0x0E
    DUPLICATE_CONFLICT = 0x0F


class State(IntEnum):
    """Transport-visible target states."""

    DISABLED = 0x00
    IDLE = 0x01
    RECEIVING_DESCRIPTOR = 0x02
    DESCRIPTOR_READY = 0x03
    PREPARING = 0x04
    READY_FOR_IMAGE = 0x05
    RECEIVING_IMAGE = 0x06
    WRITING = 0x07
    READY_TO_FINALIZE = 0x08
    FINALIZING = 0x09
    ABORTING = 0x0A
    COMPLETE = 0x0B
    FAILED = 0x0C


@dataclass(frozen=True, slots=True)
class CanFrame:
    """Transport-neutral classic-CAN frame."""

    arbitration_id: int
    data: bytes
    is_extended_id: bool = False
    is_remote_frame: bool = False

    def __post_init__(self) -> None:
        if not 0 <= self.arbitration_id <= 0x7FF:
            raise ValueError("standard CAN identifier is out of range")
        if len(self.data) > FRAME_LENGTH:
            raise ValueError("classic CAN payload exceeds eight bytes")


def validate_node_id(node_id: int) -> int:
    """Validate a non-broadcast node identifier in the reserved block."""

    if not 1 <= node_id <= 31:
        raise ValueError("node ID must be in the range 1..31")
    return node_id


def control_request_id(node_id: int) -> int:
    return CONTROL_REQUEST_BASE_ID + validate_node_id(node_id)


def data_request_id(node_id: int) -> int:
    return DATA_REQUEST_BASE_ID + validate_node_id(node_id)


def response_id(node_id: int) -> int:
    return RESPONSE_BASE_ID + validate_node_id(node_id)


def encode_u24(value: int) -> bytes:
    if not 0 <= value <= MAX_BLOCK_INDEX:
        raise ValueError("24-bit value is out of range")
    return value.to_bytes(3, "little")


def decode_u24(value: bytes) -> int:
    if len(value) != 3:
        raise ValueError("24-bit value must contain exactly three bytes")
    return int.from_bytes(value, "little")


def build_control_request(
    node_id: int,
    sequence: int,
    opcode: Opcode,
    client_id: int,
    token: int,
    parameters: bytes = b"\x00\x00\x00",
) -> CanFrame:
    """Build one exact control request."""

    if not 0 <= sequence <= 0xFF:
        raise ValueError("sequence is out of range")
    if not 1 <= client_id <= 0xFF:
        raise ValueError("client ID must be nonzero")
    if not 0 <= token <= 0xFF:
        raise ValueError("session token is out of range")
    if len(parameters) != 3:
        raise ValueError("control parameters must contain three bytes")
    return CanFrame(
        control_request_id(node_id),
        bytes((PROTOCOL_VERSION, sequence, int(opcode), client_id, token))
        + parameters,
    )


def build_data_request(
    node_id: int,
    token: int,
    block_index: int,
    payload: bytes,
) -> CanFrame:
    """Build one four-byte descriptor or image data request."""

    if not 0 <= token <= 0xFF:
        raise ValueError("session token is out of range")
    if len(payload) > DATA_BYTES_PER_BLOCK:
        raise ValueError("data payload exceeds four bytes")
    padded = payload + bytes(DATA_BYTES_PER_BLOCK - len(payload))
    return CanFrame(
        data_request_id(node_id),
        bytes((token,)) + encode_u24(block_index) + padded,
    )

