"""Command-line behavior tests for the update host tool."""

from __future__ import annotations

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from industrial_can_update.bundle import Descriptor

from .helpers import make_bundle

TOOL_ROOT = Path(__file__).resolve().parents[1]
TOOL = TOOL_ROOT / "can_update.py"


class CliTests(unittest.TestCase):
    def run_tool(
        self,
        *arguments: str,
        environment: dict[str, str] | None = None,
    ) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(TOOL), *arguments],
            check=False,
            capture_output=True,
            text=True,
            env=environment,
        )

    def test_bundle_inspect_and_force_replace(self) -> None:
        bundle = make_bundle(31)
        with tempfile.TemporaryDirectory() as directory_name:
            directory = Path(directory_name)
            descriptor_path = directory / "candidate.desc"
            image_path = directory / "candidate.bin"
            output_path = directory / "candidate.icup"
            descriptor_path.write_bytes(bundle.descriptor.raw)
            image_path.write_bytes(bundle.image)

            created = self.run_tool(
                "bundle",
                "--descriptor",
                str(descriptor_path),
                "--image",
                str(image_path),
                "--output",
                str(output_path),
            )
            self.assertEqual(created.returncode, 0, created.stderr)
            self.assertIn("signature was not verified", created.stdout)
            self.assertEqual(output_path.read_bytes(), bundle.to_bytes())

            refused = self.run_tool(
                "bundle",
                "--descriptor",
                str(descriptor_path),
                "--image",
                str(image_path),
                "--output",
                str(output_path),
            )
            self.assertEqual(refused.returncode, 2)
            self.assertIn("already exists", refused.stderr)

            replaced = self.run_tool(
                "bundle",
                "--descriptor",
                str(descriptor_path),
                "--image",
                str(image_path),
                "--output",
                str(output_path),
                "--force",
            )
            self.assertEqual(replaced.returncode, 0, replaced.stderr)

            inspected = self.run_tool("inspect", str(output_path), "--json")
            self.assertEqual(inspected.returncode, 0, inspected.stderr)
            values = json.loads(inspected.stdout)
            self.assertEqual(values["image_length"], 31)
            self.assertFalse(values["signature_verified"])

    def test_transfer_requires_physical_authorization_acknowledgement(self) -> None:
        with tempfile.TemporaryDirectory() as directory_name:
            bundle_path = Path(directory_name) / "candidate.icup"
            bundle_path.write_bytes(make_bundle(4).to_bytes())
            result = self.run_tool(
                "transfer",
                str(bundle_path),
                "--interface",
                "virtual",
                "--channel",
                "test",
                "--bitrate",
                "500000",
                "--node-id",
                "1",
                "--slot",
                "0",
            )
            self.assertEqual(result.returncode, 2)
            self.assertIn("--maintenance-authorized", result.stderr)
            self.assertNotIn("python-can", result.stderr)

    def test_missing_optional_python_can_has_clear_error(self) -> None:
        with tempfile.TemporaryDirectory() as directory_name:
            directory = Path(directory_name)
            bundle_path = directory / "candidate.icup"
            bundle_path.write_bytes(make_bundle(4).to_bytes())
            (directory / "can.py").write_text(
                "raise ImportError('intentionally unavailable')\n",
                encoding="utf-8",
            )
            environment = os.environ.copy()
            environment["PYTHONPATH"] = os.pathsep.join(
                (str(directory), str(TOOL_ROOT))
            )
            result = self.run_tool(
                "transfer",
                str(bundle_path),
                "--interface",
                "virtual",
                "--channel",
                "test",
                "--bitrate",
                "500000",
                "--node-id",
                "1",
                "--slot",
                "0",
                "--maintenance-authorized",
                environment=environment,
            )
            self.assertEqual(result.returncode, 3)
            self.assertIn("requires python-can 4.x", result.stderr)

    def test_invalid_bundle_is_rejected_before_adapter_loading(self) -> None:
        with tempfile.TemporaryDirectory() as directory_name:
            bundle_path = Path(directory_name) / "invalid.icup"
            bundle_path.write_bytes(b"invalid")
            result = self.run_tool(
                "transfer",
                str(bundle_path),
                "--interface",
                "virtual",
                "--channel",
                "test",
                "--bitrate",
                "500000",
                "--node-id",
                "1",
                "--slot",
                "0",
                "--maintenance-authorized",
            )
            self.assertEqual(result.returncode, 2)
            self.assertIn("bundle is shorter", result.stderr)

    def test_encrypted_ed25519_signer_and_bundle_flow(self) -> None:
        with tempfile.TemporaryDirectory() as directory_name:
            directory = Path(directory_name)
            image_path = directory / "image.bin"
            private_key_path = directory / "private.pem"
            descriptor_path = directory / "image.desc"
            bundle_path = directory / "image.icup"
            image_path.write_bytes(b"signed image integration test\n")
            environment = os.environ.copy()
            environment["SIV_TEST_PASSPHRASE"] = "temporary-test-secret"
            generated = subprocess.run(
                [
                    "openssl",
                    "genpkey",
                    "-algorithm",
                    "ED25519",
                    "-aes-256-cbc",
                    "-pass",
                    "env:SIV_TEST_PASSPHRASE",
                    "-out",
                    str(private_key_path),
                ],
                check=False,
                capture_output=True,
                env=environment,
            )
            self.assertEqual(generated.returncode, 0, generated.stderr)
            private_key_path.chmod(0o600)

            signed = self.run_tool(
                "sign-descriptor",
                "--image",
                str(image_path),
                "--private-key",
                str(private_key_path),
                "--firmware-version",
                "0x00010002",
                "--target-id",
                "0x00000001",
                "--key-id",
                "7",
                "--passphrase-env",
                "SIV_TEST_PASSPHRASE",
                "--output",
                str(descriptor_path),
                environment=environment,
            )
            self.assertEqual(signed.returncode, 0, signed.stderr)
            self.assertNotIn(
                "temporary-test-secret",
                signed.stdout + signed.stderr,
            )
            descriptor = Descriptor.parse(descriptor_path.read_bytes())
            self.assertEqual(descriptor.signature_algorithm, 1)
            self.assertEqual(descriptor.signing_key_id, 7)
            self.assertEqual(descriptor.firmware_version, 0x00010002)
            self.assertEqual(descriptor.target_id, 1)
            self.assertNotEqual(descriptor.signature, bytes(64))

            bundled = self.run_tool(
                "bundle",
                "--descriptor",
                str(descriptor_path),
                "--image",
                str(image_path),
                "--output",
                str(bundle_path),
            )
            self.assertEqual(bundled.returncode, 0, bundled.stderr)
            inspected = self.run_tool("inspect", str(bundle_path), "--json")
            self.assertEqual(inspected.returncode, 0, inspected.stderr)
            self.assertFalse(json.loads(inspected.stdout)["signature_verified"])

            refused = self.run_tool(
                "sign-descriptor",
                "--image",
                str(image_path),
                "--private-key",
                str(private_key_path),
                "--firmware-version",
                "1",
                "--target-id",
                "1",
                "--key-id",
                "7",
                "--passphrase-env",
                "SIV_TEST_PASSPHRASE",
                "--output",
                str(descriptor_path),
                environment=environment,
            )
            self.assertEqual(refused.returncode, 2)
            self.assertIn("already exists", refused.stderr)

    def test_signer_rejects_wrong_key_passphrase_and_policy_fields(self) -> None:
        with tempfile.TemporaryDirectory() as directory_name:
            directory = Path(directory_name)
            image_path = directory / "image.bin"
            rsa_path = directory / "rsa.pem"
            encrypted_path = directory / "encrypted.pem"
            output_path = directory / "output.desc"
            image_path.write_bytes(b"image")
            environment = os.environ.copy()
            environment["SIV_TEST_PASSPHRASE"] = "correct-secret"

            rsa = subprocess.run(
                [
                    "openssl",
                    "genpkey",
                    "-algorithm",
                    "RSA",
                    "-pkeyopt",
                    "rsa_keygen_bits:1024",
                    "-out",
                    str(rsa_path),
                ],
                check=False,
                capture_output=True,
            )
            self.assertEqual(rsa.returncode, 0, rsa.stderr)
            wrong_type = self.run_tool(
                "sign-descriptor",
                "--image",
                str(image_path),
                "--private-key",
                str(rsa_path),
                "--firmware-version",
                "1",
                "--target-id",
                "1",
                "--key-id",
                "1",
                "--output",
                str(output_path),
            )
            self.assertEqual(wrong_type.returncode, 2)
            self.assertIn("not an Ed25519 key", wrong_type.stderr)
            self.assertFalse(output_path.exists())

            encrypted = subprocess.run(
                [
                    "openssl",
                    "genpkey",
                    "-algorithm",
                    "ED25519",
                    "-aes-256-cbc",
                    "-pass",
                    "env:SIV_TEST_PASSPHRASE",
                    "-out",
                    str(encrypted_path),
                ],
                check=False,
                capture_output=True,
                env=environment,
            )
            self.assertEqual(encrypted.returncode, 0, encrypted.stderr)
            wrong_environment = environment.copy()
            wrong_environment["SIV_TEST_PASSPHRASE"] = "wrong-secret"
            wrong_passphrase = self.run_tool(
                "sign-descriptor",
                "--image",
                str(image_path),
                "--private-key",
                str(encrypted_path),
                "--firmware-version",
                "1",
                "--target-id",
                "1",
                "--key-id",
                "1",
                "--passphrase-env",
                "SIV_TEST_PASSPHRASE",
                "--output",
                str(output_path),
                environment=wrong_environment,
            )
            self.assertEqual(wrong_passphrase.returncode, 3)
            self.assertFalse(output_path.exists())

            invalid_policy = self.run_tool(
                "sign-descriptor",
                "--image",
                str(image_path),
                "--private-key",
                str(encrypted_path),
                "--firmware-version",
                "0",
                "--target-id",
                "1",
                "--key-id",
                "1",
                "--passphrase-env",
                "SIV_TEST_PASSPHRASE",
                "--output",
                str(output_path),
                environment=environment,
            )
            self.assertEqual(invalid_policy.returncode, 2)
            self.assertFalse(output_path.exists())


if __name__ == "__main__":
    unittest.main()
