"""Public trust parsing and deterministic header tests."""

from __future__ import annotations

from pathlib import Path
import subprocess
import tempfile
import unittest

from industrial_factory import TrustError, load_public_keys, render_trust_header

from .helpers import KEY_ID, TARGET_ID, ReleaseFixture


class FactoryTrustTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory(
            prefix="industrial-factory-trust-test-"
        )
        self.root = Path(self.temporary.name)
        self.fixture = ReleaseFixture(self.root)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def test_sorted_header_is_deterministic_and_public_only(self) -> None:
        forward = load_public_keys(
            [
                f"9={self.fixture.second_public_key}",
                f"{KEY_ID}={self.fixture.public_key}",
            ]
        )
        reverse = load_public_keys(
            [
                f"{KEY_ID}={self.fixture.public_key}",
                f"9={self.fixture.second_public_key}",
            ]
        )
        first = render_trust_header(forward, TARGET_ID)
        second = render_trust_header(reverse, TARGET_ID)
        self.assertEqual(first, second)
        text = first.decode("ascii")
        self.assertIn("FIRMWARE_TRUST_CONFIG_KEY_COUNT 2U", text)
        self.assertLess(text.index("Key ID 3"), text.index("Key ID 9"))
        self.assertNotIn("PRIVATE", text)
        self.assertNotIn(str(self.root), text)

    def test_private_non_ed25519_and_invalid_identifiers_are_rejected(self) -> None:
        rsa_private = self.root / "rsa-private.pem"
        rsa_public = self.root / "rsa-public.pem"
        subprocess.run(
            [
                "openssl", "genpkey", "-algorithm", "RSA",
                "-pkeyopt", "rsa_keygen_bits:2048", "-out", str(rsa_private),
            ],
            check=True,
            capture_output=True,
        )
        subprocess.run(
            [
                "openssl", "pkey", "-in", str(rsa_private),
                "-pubout", "-out", str(rsa_public),
            ],
            check=True,
            capture_output=True,
        )
        cases = [
            [f"{KEY_ID}={self.fixture.private_key}"],
            [f"{KEY_ID}={rsa_public}"],
            [f"0={self.fixture.public_key}"],
            [f"255={self.fixture.public_key}"],
            [f"{KEY_ID}={self.fixture.public_key}",
             f"{KEY_ID}={self.fixture.second_public_key}"],
            ["bad-specification"],
            [],
        ]
        for specifications in cases:
            with self.subTest(specifications=specifications):
                with self.assertRaises(TrustError):
                    load_public_keys(specifications)

    def test_symlink_and_missing_openssl_are_rejected(self) -> None:
        link = self.root / "linked-public.pem"
        link.symlink_to(self.fixture.public_key)
        with self.assertRaises(TrustError):
            load_public_keys([f"{KEY_ID}={link}"])
        with self.assertRaises(TrustError):
            load_public_keys(
                self.fixture.key_specifications(),
                openssl="definitely-not-an-openssl-command",
            )


if __name__ == "__main__":
    unittest.main()
