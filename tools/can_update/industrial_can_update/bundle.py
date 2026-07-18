"""Strict parser and assembler for Industrial Controller update bundles."""

from __future__ import annotations

from dataclasses import dataclass
import hashlib
import json
import struct
import zlib

from .protocol import DESCRIPTOR_LENGTH, MAX_IMAGE_LENGTH

BUNDLE_MAGIC = b"ICUP"
BUNDLE_VERSION = 1
BUNDLE_HEADER = struct.Struct("<4sBBHII")
BUNDLE_HEADER_LENGTH = BUNDLE_HEADER.size


class BundleError(ValueError):
    """Raised when an update descriptor or bundle is structurally invalid."""


@dataclass(frozen=True, slots=True)
class Descriptor:
    """Explicitly decoded 114-byte staging descriptor."""

    signature_algorithm: int
    signing_key_id: int
    firmware_version: int
    target_id: int
    image_length: int
    image_crc32: int
    image_sha256: bytes
    signature: bytes
    raw: bytes

    @classmethod
    def parse(cls, raw: bytes) -> "Descriptor":
        if len(raw) != DESCRIPTOR_LENGTH:
            raise BundleError(
                f"descriptor must be exactly {DESCRIPTOR_LENGTH} bytes"
            )

        descriptor = cls(
            signature_algorithm=raw[0],
            signing_key_id=raw[1],
            firmware_version=int.from_bytes(raw[2:6], "little"),
            target_id=int.from_bytes(raw[6:10], "little"),
            image_length=int.from_bytes(raw[10:14], "little"),
            image_crc32=int.from_bytes(raw[14:18], "little"),
            image_sha256=raw[18:50],
            signature=raw[50:114],
            raw=bytes(raw),
        )
        descriptor._validate_semantics()
        return descriptor

    def _validate_semantics(self) -> None:
        if self.signature_algorithm == 0:
            raise BundleError("signature algorithm must be nonzero")
        if self.signing_key_id == 0:
            raise BundleError("signing key ID must be nonzero")
        if self.firmware_version == 0:
            raise BundleError("firmware version must be nonzero")
        if self.target_id == 0:
            raise BundleError("target ID must be nonzero")
        if not 1 <= self.image_length <= MAX_IMAGE_LENGTH:
            raise BundleError(
                f"image length must be in the range 1..{MAX_IMAGE_LENGTH}"
            )
        if self.signature == bytes(len(self.signature)):
            raise BundleError("signature field must not be all zero")

    def validate_image(self, image: bytes) -> None:
        if len(image) != self.image_length:
            raise BundleError(
                "image length does not match the descriptor "
                f"({len(image)} != {self.image_length})"
            )
        computed_crc = zlib.crc32(image) & 0xFFFF_FFFF
        if computed_crc != self.image_crc32:
            raise BundleError(
                "image CRC32 does not match the descriptor "
                f"(0x{computed_crc:08X} != 0x{self.image_crc32:08X})"
            )
        computed_sha = hashlib.sha256(image).digest()
        if computed_sha != self.image_sha256:
            raise BundleError("image SHA-256 does not match the descriptor")

    def as_dict(self) -> dict[str, object]:
        return {
            "signature_algorithm": self.signature_algorithm,
            "signing_key_id": self.signing_key_id,
            "firmware_version": self.firmware_version,
            "target_id": self.target_id,
            "image_length": self.image_length,
            "image_crc32": f"0x{self.image_crc32:08X}",
            "image_sha256": self.image_sha256.hex(),
            "signature": self.signature.hex(),
            "signature_verified": False,
        }


@dataclass(frozen=True, slots=True)
class UpdateBundle:
    """Validated update descriptor and matching raw image."""

    descriptor: Descriptor
    image: bytes

    @classmethod
    def create(cls, descriptor_bytes: bytes, image: bytes) -> "UpdateBundle":
        descriptor = Descriptor.parse(descriptor_bytes)
        descriptor.validate_image(image)
        return cls(descriptor=descriptor, image=bytes(image))

    @classmethod
    def from_bytes(cls, raw: bytes) -> "UpdateBundle":
        if len(raw) < BUNDLE_HEADER_LENGTH:
            raise BundleError("bundle is shorter than its header")

        magic, version, reserved, descriptor_length, image_length, payload_crc = (
            BUNDLE_HEADER.unpack_from(raw)
        )
        if magic != BUNDLE_MAGIC:
            raise BundleError("bundle magic is invalid")
        if version != BUNDLE_VERSION:
            raise BundleError(f"unsupported bundle version {version}")
        if reserved != 0:
            raise BundleError("bundle reserved byte must be zero")
        if descriptor_length != DESCRIPTOR_LENGTH:
            raise BundleError("bundle descriptor length is invalid")
        if not 1 <= image_length <= MAX_IMAGE_LENGTH:
            raise BundleError("bundle image length is invalid")

        expected_length = BUNDLE_HEADER_LENGTH + descriptor_length + image_length
        if len(raw) != expected_length:
            raise BundleError(
                "bundle total length is invalid "
                f"({len(raw)} != {expected_length})"
            )

        payload = raw[BUNDLE_HEADER_LENGTH:]
        computed_crc = zlib.crc32(payload) & 0xFFFF_FFFF
        if computed_crc != payload_crc:
            raise BundleError("bundle payload CRC32 is invalid")

        descriptor_bytes = payload[:descriptor_length]
        image = payload[descriptor_length:]
        bundle = cls.create(descriptor_bytes, image)
        if bundle.descriptor.image_length != image_length:
            raise BundleError("bundle and descriptor image lengths differ")
        return bundle

    def to_bytes(self) -> bytes:
        self.descriptor.validate_image(self.image)
        payload = self.descriptor.raw + self.image
        payload_crc = zlib.crc32(payload) & 0xFFFF_FFFF
        header = BUNDLE_HEADER.pack(
            BUNDLE_MAGIC,
            BUNDLE_VERSION,
            0,
            DESCRIPTOR_LENGTH,
            len(self.image),
            payload_crc,
        )
        return header + payload

    def as_dict(self) -> dict[str, object]:
        result = {
            "bundle_format": BUNDLE_VERSION,
            "bundle_size": BUNDLE_HEADER_LENGTH + DESCRIPTOR_LENGTH + len(self.image),
        }
        result.update(self.descriptor.as_dict())
        return result

    def to_json(self) -> str:
        return json.dumps(self.as_dict(), indent=2, sort_keys=True)

