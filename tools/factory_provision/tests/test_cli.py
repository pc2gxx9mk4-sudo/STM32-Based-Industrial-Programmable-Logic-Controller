"""Factory-provisioning command-line contract tests."""

from __future__ import annotations

from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import tempfile
import unittest

import factory_provision

from .helpers import KEY_ID, TARGET_ID, ReleaseFixture


class FactoryCliTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory(
            prefix="industrial-factory-cli-test-"
        )
        self.root = Path(self.temporary.name)
        self.fixture = ReleaseFixture(self.root)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def arguments(self) -> list[str]:
        return [
            "--target-id", hex(TARGET_ID),
            "--key", f"{KEY_ID}={self.fixture.public_key}",
        ]

    def invoke(self, arguments: list[str]) -> tuple[int, str, str]:
        stdout = io.StringIO()
        stderr = io.StringIO()
        with redirect_stdout(stdout), redirect_stderr(stderr):
            result = factory_provision.main(arguments)
        return result, stdout.getvalue(), stderr.getvalue()

    def test_render_package_and_read_only_inspect(self) -> None:
        header = self.root / "cli-trust" / "firmware_trust_store_config.h"
        result, output, error = self.invoke(
            ["render-trust", *self.arguments(), "--output", str(header)]
        )
        self.assertEqual((result, error), (0, ""))
        self.assertIn("SHA-256=", output)
        package = self.root / "cli-package"
        result, output, error = self.invoke(
            [
                "package", *self.arguments(),
                "--bundle", str(self.fixture.bundle),
                "--bootloader", str(self.fixture.bootloader),
                "--runtime-config", str(self.fixture.runtime),
                "--trust-header", str(header),
                "--output-dir", str(package),
            ]
        )
        self.assertEqual((result, error), (0, ""))
        self.assertIn("has not been programmed", output)
        before = {path.name: path.stat().st_mtime_ns for path in package.iterdir()}
        result, output, error = self.invoke(
            ["inspect", *self.arguments(), str(package)]
        )
        self.assertEqual((result, error), (0, ""))
        self.assertIn("read-only result", output)
        after = {path.name: path.stat().st_mtime_ns for path in package.iterdir()}
        self.assertEqual(before, after)

    def test_private_key_missing_openssl_and_overwrite_fail_cleanly(self) -> None:
        output = self.root / "trust.h"
        result, _, error = self.invoke(
            [
                "render-trust",
                "--target-id", hex(TARGET_ID),
                "--key", f"{KEY_ID}={self.fixture.private_key}",
                "--output", str(output),
            ]
        )
        self.assertEqual(result, 2)
        self.assertIn("ERROR:", error)
        self.assertFalse(output.exists())

        result, _, error = self.invoke(
            [
                "render-trust", *self.arguments(),
                "--openssl", "missing-openssl-command",
                "--output", str(output),
            ]
        )
        self.assertEqual(result, 2)
        self.assertIn("was not found", error)
        self.assertFalse(output.exists())

        result, _, _ = self.invoke(
            ["render-trust", *self.arguments(), "--output", str(output)]
        )
        self.assertEqual(result, 0)
        original = output.read_bytes()
        result, _, error = self.invoke(
            ["render-trust", *self.arguments(), "--output", str(output)]
        )
        self.assertEqual(result, 2)
        self.assertIn("already exists", error)
        self.assertEqual(output.read_bytes(), original)


if __name__ == "__main__":
    unittest.main()
