"""Command-line behavior tests for the update host tool."""

from __future__ import annotations

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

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


if __name__ == "__main__":
    unittest.main()

