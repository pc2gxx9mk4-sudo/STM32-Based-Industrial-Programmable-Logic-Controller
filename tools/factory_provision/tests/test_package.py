"""Factory package transaction, inspection, and corruption tests."""

from __future__ import annotations

import json
from pathlib import Path
import struct
import tempfile
import unittest

from industrial_can_update.bundle import UpdateBundle

from industrial_factory import (
    FactoryFormatError,
    TrustError,
    create_package,
    inspect_package,
)
from industrial_factory.formats import (
    BOOT_RECORD_OFFSET,
    FRAM_SIZE,
    NOR_SIZE,
    RECOVERY_IMAGE_OFFSET,
    RECOVERY_MANIFEST_OFFSET,
)

from .helpers import TARGET_ID, ReleaseFixture, custom_runtime_values


class FactoryPackageTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory(
            prefix="industrial-factory-package-test-"
        )
        self.root = Path(self.temporary.name)
        self.fixture = ReleaseFixture(self.root)
        self.package = self.root / "package"
        self.keys = self.fixture.keys()

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def create(self, destination: Path | None = None):
        return create_package(
            bundle_path=self.fixture.bundle,
            bootloader_path=self.fixture.bootloader,
            runtime_path=self.fixture.runtime,
            trust_header_path=self.fixture.trust_header,
            destination=self.package if destination is None else destination,
            keys=self.keys,
            target_id=TARGET_ID,
        )

    def inspect(self, directory: Path | None = None):
        return inspect_package(
            self.package if directory is None else directory,
            keys=self.keys,
            target_id=TARGET_ID,
        )

    def test_complete_package_layout_and_inspection(self) -> None:
        manifest = self.create()
        inspected = self.inspect()
        self.assertEqual(inspected, manifest)
        self.assertEqual((self.package / "fram.bin").stat().st_size, FRAM_SIZE)
        self.assertEqual((self.package / "nor.bin").stat().st_size, NOR_SIZE)
        self.assertEqual(
            (self.package / "application.bin").read_bytes(),
            self.fixture.application.read_bytes(),
        )
        self.assertEqual(
            (self.package / "descriptor.bin").read_bytes(),
            self.fixture.descriptor.read_bytes(),
        )
        plan = json.loads(
            (self.package / "programming-plan.json").read_text(encoding="utf-8")
        )
        self.assertTrue(plan["claims"]["factory_hil_required"])
        self.assertEqual(
            plan["safety_state"]["fixture"],
            "RESET_HELD_OUTPUTS_HARDWARE_DISABLED",
        )
        self.assertEqual(
            plan["ordered_steps"][1]["expected_mcu"],
            "STM32F446RET6",
        )

    def test_custom_profile_programming_plan_targets_vet6(self) -> None:
        self.fixture.runtime.write_text(
            json.dumps(custom_runtime_values(), indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )
        self.create()
        plan = json.loads(
            (self.package / "programming-plan.json").read_text(encoding="utf-8")
        )
        self.assertEqual(
            plan["ordered_steps"][1]["expected_mcu"],
            "STM32F446VET6",
        )
        self.assertEqual(
            self.inspect()["runtime_configuration"]["profile"],
            "stm32f446ve-lqfp100-v1",
        )

    def test_repeated_generation_is_byte_identical(self) -> None:
        self.create()
        second = self.root / "package-second"
        self.create(second)
        first_names = sorted(path.name for path in self.package.iterdir())
        second_names = sorted(path.name for path in second.iterdir())
        self.assertEqual(first_names, second_names)
        for name in first_names:
            with self.subTest(name=name):
                self.assertEqual(
                    (self.package / name).read_bytes(),
                    (second / name).read_bytes(),
                )

    def test_existing_destination_and_prepublish_failures(self) -> None:
        self.package.mkdir()
        marker = self.package / "operator-record.txt"
        marker.write_text("preserve\n", encoding="utf-8")
        with self.assertRaises(FactoryFormatError):
            self.create()
        self.assertEqual(marker.read_text(encoding="utf-8"), "preserve\n")

        self.package.rmdir() if not any(self.package.iterdir()) else None
        bad_destination = self.root / "must-not-publish"
        original = self.fixture.trust_header.read_bytes()
        self.fixture.trust_header.write_bytes(original[:-1] + b"X")
        with self.assertRaises(TrustError):
            self.create(bad_destination)
        self.assertFalse(bad_destination.exists())

    def test_identity_signature_vector_and_length_failures_do_not_publish(self) -> None:
        inputs = [
            (self.fixture.bundle, 20),
            (self.fixture.bundle, -1),
            (self.fixture.bootloader, 0),
        ]
        for index, (path, offset) in enumerate(inputs):
            original = path.read_bytes()
            candidate = bytearray(original)
            candidate[offset] ^= 0x40
            path.write_bytes(candidate)
            destination = self.root / f"rejected-{index}"
            try:
                with self.assertRaises((FactoryFormatError, TrustError, ValueError)):
                    self.create(destination)
                self.assertFalse(destination.exists())
            finally:
                path.write_bytes(original)

        original_bootloader = self.fixture.bootloader.read_bytes()
        invalid_bootloader = bytearray(original_bootloader)
        invalid_bootloader[4] &= 0xFE
        self.fixture.bootloader.write_bytes(invalid_bootloader)
        invalid_boot_destination = self.root / "invalid-boot-vector"
        try:
            with self.assertRaises(FactoryFormatError):
                self.create(invalid_boot_destination)
            self.assertFalse(invalid_boot_destination.exists())
        finally:
            self.fixture.bootloader.write_bytes(original_bootloader)

        for index, vector_value in enumerate((0x20000004, 0x08010008)):
            application = bytearray(self.fixture.application.read_bytes())
            if index == 0:
                struct.pack_into("<I", application, 0, vector_value)
            else:
                struct.pack_into("<I", application, 4, vector_value)
            bad_bundle = self.root / f"bad-vector-{index}.icup"
            bad_descriptor = self.root / f"bad-vector-{index}.descriptor"
            self.fixture.write_signed_bundle(
                bytes(application), bad_descriptor, bad_bundle
            )
            destination = self.root / f"bad-vector-package-{index}"
            with self.assertRaises(FactoryFormatError):
                create_package(
                    bundle_path=bad_bundle,
                    bootloader_path=self.fixture.bootloader,
                    runtime_path=self.fixture.runtime,
                    trust_header_path=self.fixture.trust_header,
                    destination=destination,
                    keys=self.keys,
                    target_id=TARGET_ID,
                )
            self.assertFalse(destination.exists())

        destination = self.root / "wrong-target"
        with self.assertRaises(TrustError):
            create_package(
                bundle_path=self.fixture.bundle,
                bootloader_path=self.fixture.bootloader,
                runtime_path=self.fixture.runtime,
                trust_header_path=self.fixture.trust_header,
                destination=destination,
                keys=self.keys,
                target_id=TARGET_ID + 1,
            )
        self.assertFalse(destination.exists())

        descriptor = bytearray(self.fixture.descriptor.read_bytes())
        descriptor[-1] ^= 0x01
        invalid_signature_bundle = self.root / "invalid-signature.icup"
        invalid_signature_bundle.write_bytes(
            UpdateBundle.create(
                bytes(descriptor),
                self.fixture.application.read_bytes(),
            ).to_bytes()
        )
        destination = self.root / "invalid-signature-package"
        with self.assertRaises(TrustError):
            create_package(
                bundle_path=invalid_signature_bundle,
                bootloader_path=self.fixture.bootloader,
                runtime_path=self.fixture.runtime,
                trust_header_path=self.fixture.trust_header,
                destination=destination,
                keys=self.keys,
                target_id=TARGET_ID,
            )
        self.assertFalse(destination.exists())

    def test_inspector_rejects_every_artifact_class_and_erased_range(self) -> None:
        self.create()
        corruptions = [
            ("application.bin", 17),
            ("bootloader.bin", 17),
            ("descriptor.bin", 49),
            ("firmware_trust_store_config.h", 10),
            ("fram.bin", 30),
            ("fram.bin", BOOT_RECORD_OFFSET + 50),
            ("fram.bin", 0x0600),
            ("nor.bin", RECOVERY_MANIFEST_OFFSET + 32),
            ("nor.bin", RECOVERY_IMAGE_OFFSET + 20),
            ("nor.bin", 0x020000),
        ]
        for name, offset in corruptions:
            with self.subTest(name=name, offset=offset):
                path = self.package / name
                original = path.read_bytes()
                changed = bytearray(original)
                changed[offset] ^= 0x01
                path.write_bytes(changed)
                try:
                    with self.assertRaises((FactoryFormatError, TrustError, ValueError)):
                        self.inspect()
                finally:
                    path.write_bytes(original)

        for name, path_key in (
            ("manifest.json", "release_counter"),
            ("programming-plan.json", "plan_format"),
        ):
            with self.subTest(name=name):
                path = self.package / name
                original = path.read_bytes()
                value = json.loads(original)
                value[path_key] = 999
                path.write_text(
                    json.dumps(value, indent=2, sort_keys=True) + "\n",
                    encoding="utf-8",
                )
                try:
                    with self.assertRaises(FactoryFormatError):
                        self.inspect()
                finally:
                    path.write_bytes(original)

    def test_inspector_rejects_unsafe_or_inexact_package(self) -> None:
        self.create()
        extra = self.package / "unexpected.txt"
        extra.write_text("unexpected\n", encoding="utf-8")
        with self.assertRaises(FactoryFormatError):
            self.inspect()
        extra.unlink()

        application = self.package / "application.bin"
        original = application.read_bytes()
        application.write_bytes(original[:-1])
        with self.assertRaises((FactoryFormatError, ValueError)):
            self.inspect()
        application.write_bytes(original)

        descriptor = self.package / "descriptor.bin"
        descriptor.unlink()
        descriptor.symlink_to(self.fixture.descriptor)
        with self.assertRaises(FactoryFormatError):
            self.inspect()


if __name__ == "__main__":
    unittest.main()
