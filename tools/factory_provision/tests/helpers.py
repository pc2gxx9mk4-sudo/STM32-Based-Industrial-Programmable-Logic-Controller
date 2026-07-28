"""Temporary signed-release fixtures for factory-provisioning tests."""

from __future__ import annotations

import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

CAN_UPDATE_ROOT = Path(__file__).resolve().parents[2] / "can_update"
if str(CAN_UPDATE_ROOT) not in sys.path:
    sys.path.insert(0, str(CAN_UPDATE_ROOT))

from industrial_can_update.bundle import (
    UpdateBundle,
    build_descriptor_prefix,
    canonical_message_from_prefix,
)

from industrial_factory import load_public_keys, render_trust_header

TARGET_ID = 0x49434E31
RELEASE_COUNTER = 7
KEY_ID = 3


def run_checked(arguments: list[str]) -> subprocess.CompletedProcess[bytes]:
    return subprocess.run(arguments, check=True, capture_output=True)


def runtime_values() -> dict[str, object]:
    return {
        "profile": "stm32f446re-lqfp64-v1",
        "can_node_id": 1,
        "modbus_unit_address": 1,
        "status_telemetry_period_ms": 100,
        "analog_telemetry_period_ms": 500,
        "diagnostic_telemetry_period_ms": 1000,
        "analog_channels": [
            {
                "unit": "millivolts",
                "adc_max_raw": 4095,
                "gain_numerator": 3300,
                "gain_denominator": 4095,
                "offset": 0,
                "normal_min": 500,
                "normal_max": 2800,
                "confirmation_ms": 100,
                "stale_timeout_ms": 100,
            }
        ],
    }


def custom_runtime_values() -> dict[str, object]:
    return {
        "profile": "stm32f446ve-lqfp100-v1",
        "can_node_id": 1,
        "modbus_unit_address": 1,
        "status_telemetry_period_ms": 100,
        "analog_telemetry_period_ms": 500,
        "diagnostic_telemetry_period_ms": 1000,
        "analog_channels": [
            {
                "unit": "millivolts",
                "adc_max_raw": 4095,
                "gain_numerator": 13200,
                "gain_denominator": 4095,
                "offset": 0,
                "normal_min": 0,
                "normal_max": 10500,
                "confirmation_ms": 100,
                "stale_timeout_ms": 100,
            },
            {
                "unit": "microamps",
                "adc_max_raw": 4095,
                "gain_numerator": 27500,
                "gain_denominator": 4095,
                "offset": 0,
                "normal_min": 3600,
                "normal_max": 21000,
                "confirmation_ms": 100,
                "stale_timeout_ms": 100,
            },
        ],
    }


def image(origin: int, length: int, salt: int) -> bytes:
    content = bytearray((index * 29 + salt) & 0xFF for index in range(length))
    struct.pack_into("<II", content, 0, 0x20020000, origin + 9)
    return bytes(content)


class ReleaseFixture:
    def __init__(self, root: Path) -> None:
        self.root = root
        self.private_key = root / "release-private.pem"
        self.public_key = root / "release-public.pem"
        self.second_private_key = root / "second-private.pem"
        self.second_public_key = root / "second-public.pem"
        self.application = root / "application.bin"
        self.bootloader = root / "bootloader.bin"
        self.descriptor = root / "descriptor.bin"
        self.bundle = root / "release.icup"
        self.runtime = root / "runtime.json"
        self.trust_header = root / "firmware_trust_store_config.h"

        self._generate_key(self.private_key, self.public_key)
        self._generate_key(self.second_private_key, self.second_public_key)
        application = image(0x08010000, 1024, 11)
        bootloader = image(0x08000000, 768, 37)
        self.application.write_bytes(application)
        self.bootloader.write_bytes(bootloader)
        self.write_signed_bundle(application, self.descriptor, self.bundle)
        self.runtime.write_text(
            json.dumps(runtime_values(), indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )
        keys = self.keys()
        self.trust_header.write_bytes(render_trust_header(keys, TARGET_ID))

    def write_signed_bundle(
        self,
        application: bytes,
        descriptor_path: Path,
        bundle_path: Path,
        *,
        target_id: int = TARGET_ID,
        release_counter: int = RELEASE_COUNTER,
    ) -> None:
        prefix = build_descriptor_prefix(
            application,
            firmware_version=release_counter,
            target_id=target_id,
            key_id=KEY_ID,
        )
        message = self.root / "message.bin"
        signature = self.root / "signature.bin"
        message.write_bytes(canonical_message_from_prefix(prefix))
        run_checked(
            [
                "openssl",
                "pkeyutl",
                "-sign",
                "-rawin",
                "-inkey",
                str(self.private_key),
                "-in",
                str(message),
                "-out",
                str(signature),
            ]
        )
        descriptor = prefix + signature.read_bytes()
        descriptor_path.write_bytes(descriptor)
        bundle_path.write_bytes(UpdateBundle.create(descriptor, application).to_bytes())

    @staticmethod
    def _generate_key(private_key: Path, public_key: Path) -> None:
        run_checked(
            [
                "openssl",
                "genpkey",
                "-algorithm",
                "ED25519",
                "-out",
                str(private_key),
            ]
        )
        run_checked(
            [
                "openssl",
                "pkey",
                "-in",
                str(private_key),
                "-pubout",
                "-out",
                str(public_key),
            ]
        )

    def key_specifications(self) -> list[str]:
        return [f"{KEY_ID}={self.public_key}"]

    def keys(self):
        return load_public_keys(self.key_specifications())


def copy_package(source: Path, destination: Path) -> None:
    shutil.copytree(source, destination)
