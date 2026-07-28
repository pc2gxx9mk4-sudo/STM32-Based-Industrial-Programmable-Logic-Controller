"""Update bundle format and validation tests."""

from __future__ import annotations

import hashlib
import unittest
import zlib

from industrial_can_update.bundle import (
    BUNDLE_HEADER_LENGTH,
    BundleError,
    Descriptor,
    SIGNATURE_DOMAIN,
    UpdateBundle,
    build_descriptor_prefix,
    canonical_message_from_prefix,
)
from industrial_can_update.protocol import DESCRIPTOR_LENGTH, MAX_IMAGE_LENGTH

from .helpers import make_bundle, make_descriptor


class BundleTests(unittest.TestCase):
    def test_round_trip_is_byte_exact(self) -> None:
        bundle = make_bundle(257)
        encoded = bundle.to_bytes()
        decoded = UpdateBundle.from_bytes(encoded)
        self.assertEqual(decoded, bundle)
        self.assertEqual(decoded.to_bytes(), encoded)
        self.assertEqual(encoded[:4], b"ICUP")
        self.assertEqual(encoded[4], 1)
        self.assertEqual(encoded[5], 0)
        self.assertEqual(int.from_bytes(encoded[6:8], "little"), DESCRIPTOR_LENGTH)

    def test_header_and_payload_corruption_are_rejected(self) -> None:
        encoded = bytearray(make_bundle(13).to_bytes())
        for index in (0, 4, 5, 6, 8, 12, BUNDLE_HEADER_LENGTH, len(encoded) - 1):
            corrupted = bytearray(encoded)
            corrupted[index] ^= 0x5A
            with self.subTest(index=index):
                with self.assertRaises(BundleError):
                    UpdateBundle.from_bytes(bytes(corrupted))

    def test_every_truncation_and_trailing_bytes_are_rejected(self) -> None:
        encoded = make_bundle(33).to_bytes()
        for length in range(len(encoded)):
            with self.subTest(length=length):
                with self.assertRaises(BundleError):
                    UpdateBundle.from_bytes(encoded[:length])
        with self.assertRaises(BundleError):
            UpdateBundle.from_bytes(encoded + b"\x00")

    def test_descriptor_semantic_fields_are_rejected(self) -> None:
        image = b"firmware"
        valid = bytearray(make_descriptor(image))
        mutations = {
            "algorithm": (0, 0),
            "key": (1, 0),
            "firmware": (2, 0),
            "target": (6, 0),
        }
        for name, (offset, value) in mutations.items():
            candidate = bytearray(valid)
            width = 1 if offset < 2 else 4
            candidate[offset : offset + width] = value.to_bytes(width, "little")
            with self.subTest(name=name):
                with self.assertRaises(BundleError):
                    Descriptor.parse(bytes(candidate))
        candidate = bytearray(valid)
        candidate[50:114] = bytes(64)
        with self.assertRaises(BundleError):
            Descriptor.parse(bytes(candidate))

    def test_image_length_crc_and_sha_must_match(self) -> None:
        image = b"abc123"
        descriptor = make_descriptor(image)
        for candidate in (b"abc12", b"abc124"):
            with self.subTest(candidate=candidate):
                with self.assertRaises(BundleError):
                    UpdateBundle.create(descriptor, candidate)

        wrong_crc = bytearray(descriptor)
        wrong_crc[14:18] = (zlib.crc32(image) ^ 1).to_bytes(4, "little")
        with self.assertRaises(BundleError):
            UpdateBundle.create(bytes(wrong_crc), image)

        wrong_sha = bytearray(descriptor)
        wrong_sha[18:50] = hashlib.sha256(image + b"x").digest()
        with self.assertRaises(BundleError):
            UpdateBundle.create(bytes(wrong_sha), image)

    def test_descriptor_and_image_bounds(self) -> None:
        with self.assertRaises(BundleError):
            Descriptor.parse(bytes(DESCRIPTOR_LENGTH - 1))
        with self.assertRaises(BundleError):
            Descriptor.parse(bytes(DESCRIPTOR_LENGTH + 1))

        descriptor = bytearray(make_descriptor(b"x"))
        descriptor[10:14] = (MAX_IMAGE_LENGTH + 1).to_bytes(4, "little")
        with self.assertRaises(BundleError):
            Descriptor.parse(bytes(descriptor))

        maximum_image = bytes((index * 17) & 0xFF for index in range(MAX_IMAGE_LENGTH))
        maximum_bundle = UpdateBundle.create(
            make_descriptor(maximum_image),
            maximum_image,
        )
        self.assertEqual(
            UpdateBundle.from_bytes(maximum_bundle.to_bytes()),
            maximum_bundle,
        )

    def test_inspection_never_claims_signature_verification(self) -> None:
        values = make_bundle(5).as_dict()
        self.assertFalse(values["signature_verified"])
        self.assertEqual(values["image_length"], 5)
        self.assertIn('"signature_verified": false', make_bundle(5).to_json())

    def test_signed_message_is_exact_domain_plus_descriptor_prefix(self) -> None:
        image = b"signed image"
        prefix = build_descriptor_prefix(
            image,
            firmware_version=0x01020304,
            target_id=0x11223344,
            key_id=0x7E,
        )
        message = canonical_message_from_prefix(prefix)
        self.assertEqual(len(prefix), 50)
        self.assertEqual(len(message), 66)
        self.assertEqual(message[:16], SIGNATURE_DOMAIN)
        self.assertEqual(message[16:], prefix)
        self.assertEqual(prefix[2:6], b"\x04\x03\x02\x01")
        self.assertEqual(prefix[6:10], b"\x44\x33\x22\x11")
        for values in (
            {"firmware_version": 0, "target_id": 1, "key_id": 1},
            {"firmware_version": 1, "target_id": 0, "key_id": 1},
            {"firmware_version": 1, "target_id": 1, "key_id": 0},
            {"firmware_version": 1, "target_id": 1, "key_id": 0xFF},
        ):
            with self.subTest(values=values):
                with self.assertRaises(BundleError):
                    build_descriptor_prefix(image, **values)


if __name__ == "__main__":
    unittest.main()
