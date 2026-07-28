"""Deterministic factory package assembly and independent inspection."""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
from typing import Any

CAN_UPDATE_ROOT = Path(__file__).resolve().parents[2] / "can_update"
if str(CAN_UPDATE_ROOT) not in sys.path:
    sys.path.insert(0, str(CAN_UPDATE_ROOT))

from industrial_can_update.bundle import UpdateBundle

from .formats import (
    APPLICATION_MAX_LENGTH,
    APPLICATION_ORIGIN,
    BOOTLOADER_MAX_LENGTH,
    BOOTLOADER_ORIGIN,
    BOOT_RECORD_LENGTH,
    BOOT_RECORD_OFFSET,
    CONFIG_SLOT_SIZE,
    FRAM_SIZE,
    NOR_SIZE,
    RECOVERY_IMAGE_OFFSET,
    RECOVERY_MANIFEST_OFFSET,
    RUNTIME_PROFILE_MCUS,
    FactoryFormatError,
    ImageIdentity,
    build_fram_image,
    build_nor_image,
    crc32,
    decode_boot_record,
    decode_configuration_slot,
    decode_recovery_manifest,
    encode_runtime_payload,
    parse_runtime_json,
    validate_vectors,
)
from .trust import (
    PublicKey,
    TrustError,
    render_trust_header,
    verify_ed25519,
)

PACKAGE_FILES = {
    "application.bin",
    "bootloader.bin",
    "descriptor.bin",
    "firmware_trust_store_config.h",
    "fram.bin",
    "manifest.json",
    "nor.bin",
    "programming-plan.json",
}
MAX_BUNDLE_LENGTH = 16 + 114 + APPLICATION_MAX_LENGTH
MAX_BOOTLOADER_LENGTH = BOOTLOADER_MAX_LENGTH
MAX_HEADER_LENGTH = 65_536
MAX_JSON_LENGTH = 65_536


def _bounded_read(path: Path, maximum: int, label: str) -> bytes:
    try:
        size = path.stat().st_size
    except OSError as error:
        raise FactoryFormatError(f"{label} cannot be read: {path}") from error
    if path.is_symlink() or not path.is_file() or not 1 <= size <= maximum:
        raise FactoryFormatError(f"{label} has an invalid type or size")
    content = path.read_bytes()
    if len(content) != size or not 1 <= len(content) <= maximum:
        raise FactoryFormatError(f"{label} changed while being read")
    return content


def _identity(bundle: UpdateBundle) -> ImageIdentity:
    descriptor = bundle.descriptor
    return ImageIdentity(
        product_id=descriptor.target_id,
        release_counter=descriptor.firmware_version,
        image_length=descriptor.image_length,
        image_crc32=descriptor.image_crc32,
        image_sha256=descriptor.image_sha256,
    )


def _matching_key(keys: list[PublicKey], key_id: int) -> PublicKey:
    matches = [key for key in keys if key.key_id == key_id]
    if len(matches) != 1:
        raise TrustError(
            f"descriptor signing key ID {key_id} is not uniquely trusted"
        )
    return matches[0]


def _artifact_entry(content: bytes) -> dict[str, object]:
    return {
        "length": len(content),
        "sha256": hashlib.sha256(content).hexdigest(),
    }


def _manifest(
    artifacts: dict[str, bytes],
    runtime: dict[str, object],
    identity: ImageIdentity,
    keys: list[PublicKey],
    descriptor_key_id: int,
) -> dict[str, object]:
    return {
        "package_format": 1,
        "product_target_id": f"0x{identity.product_id:08X}",
        "release_counter": identity.release_counter,
        "image_crc32": f"0x{identity.image_crc32:08X}",
        "image_sha256": identity.image_sha256.hex(),
        "descriptor_key_id": descriptor_key_id,
        "runtime_configuration": runtime,
        "trusted_public_keys": [
            {
                "key_id": key.key_id,
                "raw_public_key_sha256": key.fingerprint,
            }
            for key in keys
        ],
        "artifacts": {
            name: _artifact_entry(content)
            for name, content in sorted(artifacts.items())
        },
        "programming_layout": {
            "bootloader": {
                "artifact": "bootloader.bin",
                "address": "0x08000000",
                "partition_length": BOOTLOADER_MAX_LENGTH,
            },
            "application": {
                "artifact": "application.bin",
                "address": "0x08010000",
                "partition_length": APPLICATION_MAX_LENGTH,
            },
            "fram": {
                "artifact": "fram.bin",
                "device_length": FRAM_SIZE,
                "configuration_slot_a": "0x0000",
                "boot_metadata_record_0": "0x0800",
            },
            "nor": {
                "artifact": "nor.bin",
                "device_length": NOR_SIZE,
                "recovery_manifest": "0x100000",
                "recovery_image": "0x101000",
            },
        },
    }


def _programming_plan(manifest: dict[str, object]) -> dict[str, object]:
    artifacts = manifest["artifacts"]
    runtime = manifest["runtime_configuration"]
    profile = runtime["profile"]
    expected_mcu = RUNTIME_PROFILE_MCUS.get(profile)
    if expected_mcu is None:
        raise FactoryFormatError("manifest runtime profile is not supported")
    return {
        "plan_format": 1,
        "package_format": 1,
        "safety_state": {
            "fixture": "RESET_HELD_OUTPUTS_HARDWARE_DISABLED",
            "loads": "DISCONNECTED",
            "power": "CURRENT_LIMITED_STABLE_SUPPLY",
        },
        "ordered_steps": [
            {
                "step": 1,
                "action": "VERIFY_RELEASE_APPROVAL_AND_TRUST_HEADER",
                "artifact": "firmware_trust_store_config.h",
                "sha256": artifacts["firmware_trust_store_config.h"]["sha256"],
            },
            {
                "step": 2,
                "action": "IDENTIFY_EMPTY_TARGET_AND_READ_EXISTING_OPTION_BYTES",
                "expected_mcu": expected_mcu,
                "expected_flash_bytes": 524288,
            },
            {
                "step": 3,
                "action": "PROGRAM_AND_READBACK_VERIFY_SPI_NOR",
                "artifact": "nor.bin",
                "sha256": artifacts["nor.bin"]["sha256"],
            },
            {
                "step": 4,
                "action": "PROGRAM_AND_READBACK_VERIFY_SPI_FRAM",
                "artifact": "fram.bin",
                "sha256": artifacts["fram.bin"]["sha256"],
            },
            {
                "step": 5,
                "action": "PROGRAM_AND_VERIFY_RELOCATED_APPLICATION",
                "artifact": "application.bin",
                "address": "0x08010000",
                "sha256": artifacts["application.bin"]["sha256"],
            },
            {
                "step": 6,
                "action": "PROGRAM_AND_VERIFY_BOOTLOADER",
                "artifact": "bootloader.bin",
                "address": "0x08000000",
                "sha256": artifacts["bootloader.bin"]["sha256"],
            },
            {
                "step": 7,
                "action": "REVIEW_AND_APPLY_APPROVED_OPTION_BYTE_POLICY",
                "gate": "RELEASE_PROCESS_REQUIRED",
            },
            {
                "step": 8,
                "action": "CONTROLLED_RESET_AND_READ_ONLY_ACCEPTANCE",
                "required_state": "STANDBY_OR_FAIL_CLOSED_INITIALIZING",
                "nonzero_outputs_forbidden": True,
            },
            {
                "step": 9,
                "action": "ARCHIVE_PER_UNIT_READBACK_HASHES_AND_TRACEABILITY",
                "gate": "MES_OR_RELEASE_RECORD_REQUIRED",
            },
        ],
        "claims": {
            "package_generated_is_not_programmed": True,
            "factory_hil_required": True,
            "power_cut_required": True,
        },
    }


def _json_bytes(value: object) -> bytes:
    return (json.dumps(value, indent=2, sort_keys=True) + "\n").encode("utf-8")


def _write_sync(path: Path, content: bytes) -> None:
    with path.open("xb") as output:
        output.write(content)
        output.flush()
        os.fsync(output.fileno())


def create_package(
    *,
    bundle_path: Path,
    bootloader_path: Path,
    runtime_path: Path,
    trust_header_path: Path,
    destination: Path,
    keys: list[PublicKey],
    target_id: int,
    openssl: str = "openssl",
) -> dict[str, object]:
    """Create and self-inspect one complete factory package directory."""

    if destination.exists() or destination.is_symlink():
        raise FactoryFormatError(f"destination already exists: {destination}")
    if not 1 <= target_id <= 0xFFFF_FFFF:
        raise FactoryFormatError("product target ID is invalid")
    expected_header = render_trust_header(keys, target_id)
    actual_header = _bounded_read(
        trust_header_path,
        MAX_HEADER_LENGTH,
        "trust header",
    )
    if actual_header != expected_header:
        raise TrustError("trust header does not match the selected public keys")

    raw_bundle = _bounded_read(bundle_path, MAX_BUNDLE_LENGTH, "update bundle")
    bundle = UpdateBundle.from_bytes(raw_bundle)
    if bundle.descriptor.image_length > APPLICATION_MAX_LENGTH:
        raise FactoryFormatError("signed application exceeds the boot partition")
    if bundle.descriptor.target_id != target_id:
        raise TrustError("signed application target does not match release trust")
    key = _matching_key(keys, bundle.descriptor.signing_key_id)
    verify_ed25519(
        key,
        bundle.descriptor.canonical_message(),
        bundle.descriptor.signature,
        openssl,
    )

    application = bundle.image
    bootloader = _bounded_read(
        bootloader_path,
        MAX_BOOTLOADER_LENGTH,
        "bootloader binary",
    )
    validate_vectors(
        application,
        APPLICATION_ORIGIN,
        APPLICATION_MAX_LENGTH,
        "application",
    )
    validate_vectors(
        bootloader,
        BOOTLOADER_ORIGIN,
        BOOTLOADER_MAX_LENGTH,
        "bootloader",
    )
    runtime_raw = _bounded_read(runtime_path, 16_384, "runtime JSON")
    runtime = parse_runtime_json(runtime_raw)
    runtime_payload = encode_runtime_payload(runtime)
    identity = _identity(bundle)
    fram = build_fram_image(runtime_payload, identity)
    nor = build_nor_image(bundle.descriptor.raw, application)

    artifacts = {
        "application.bin": application,
        "bootloader.bin": bootloader,
        "descriptor.bin": bundle.descriptor.raw,
        "firmware_trust_store_config.h": expected_header,
        "fram.bin": fram,
        "nor.bin": nor,
    }
    manifest = _manifest(
        artifacts,
        runtime,
        identity,
        keys,
        bundle.descriptor.signing_key_id,
    )
    plan = _programming_plan(manifest)
    parent = destination.parent
    parent.mkdir(parents=True, exist_ok=True)
    temporary = Path(
        tempfile.mkdtemp(prefix=f".{destination.name}.", dir=parent)
    )
    try:
        for name, content in artifacts.items():
            _write_sync(temporary / name, content)
        _write_sync(temporary / "manifest.json", _json_bytes(manifest))
        _write_sync(temporary / "programming-plan.json", _json_bytes(plan))
        inspect_package(
            temporary,
            keys=keys,
            target_id=target_id,
            openssl=openssl,
        )
        directory_fd = os.open(temporary, os.O_RDONLY)
        try:
            os.fsync(directory_fd)
        finally:
            os.close(directory_fd)
        os.rename(temporary, destination)
        parent_fd = os.open(parent, os.O_RDONLY)
        try:
            os.fsync(parent_fd)
        finally:
            os.close(parent_fd)
    finally:
        if temporary.exists():
            shutil.rmtree(temporary)
    return manifest


def _load_json(path: Path, label: str) -> dict[str, Any]:
    raw = _bounded_read(path, MAX_JSON_LENGTH, label)
    try:
        value = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise FactoryFormatError(f"{label} is invalid JSON") from error
    if type(value) is not dict:
        raise FactoryFormatError(f"{label} must contain an object")
    return value


def inspect_package(
    directory: Path,
    *,
    keys: list[PublicKey],
    target_id: int,
    openssl: str = "openssl",
) -> dict[str, object]:
    """Independently validate every package artifact without writing."""

    if directory.is_symlink() or not directory.is_dir():
        raise FactoryFormatError("package path is not a normal directory")
    names = {entry.name for entry in directory.iterdir()}
    if names != PACKAGE_FILES:
        raise FactoryFormatError("package file set is not exact")
    for entry in directory.iterdir():
        if entry.is_symlink() or not entry.is_file():
            raise FactoryFormatError(f"package entry is unsafe: {entry.name}")

    application = _bounded_read(
        directory / "application.bin",
        APPLICATION_MAX_LENGTH,
        "application",
    )
    bootloader = _bounded_read(
        directory / "bootloader.bin",
        BOOTLOADER_MAX_LENGTH,
        "bootloader",
    )
    descriptor = _bounded_read(directory / "descriptor.bin", 114, "descriptor")
    if len(descriptor) != 114:
        raise FactoryFormatError("descriptor length is invalid")
    header = _bounded_read(
        directory / "firmware_trust_store_config.h",
        MAX_HEADER_LENGTH,
        "trust header",
    )
    fram = _bounded_read(directory / "fram.bin", FRAM_SIZE, "F-RAM image")
    nor = _bounded_read(directory / "nor.bin", NOR_SIZE, "NOR image")
    if len(fram) != FRAM_SIZE or len(nor) != NOR_SIZE:
        raise FactoryFormatError("external-memory image size is invalid")

    bundle = UpdateBundle.create(descriptor, application)
    if bundle.descriptor.target_id != target_id:
        raise TrustError("package target does not match release trust")
    key = _matching_key(keys, bundle.descriptor.signing_key_id)
    verify_ed25519(
        key,
        bundle.descriptor.canonical_message(),
        bundle.descriptor.signature,
        openssl,
    )
    expected_header = render_trust_header(keys, target_id)
    if header != expected_header:
        raise TrustError("package trust header is inconsistent")
    validate_vectors(
        application,
        APPLICATION_ORIGIN,
        APPLICATION_MAX_LENGTH,
        "application",
    )
    validate_vectors(
        bootloader,
        BOOTLOADER_ORIGIN,
        BOOTLOADER_MAX_LENGTH,
        "bootloader",
    )

    manifest = _load_json(directory / "manifest.json", "manifest")
    runtime_value = manifest.get("runtime_configuration")
    runtime = parse_runtime_json(_json_bytes(runtime_value))
    runtime_payload = encode_runtime_payload(runtime)
    if decode_configuration_slot(fram[:CONFIG_SLOT_SIZE]) != runtime_payload:
        raise FactoryFormatError("F-RAM runtime payload is inconsistent")
    identity = _identity(bundle)
    boot_identity = decode_boot_record(
        fram[BOOT_RECORD_OFFSET : BOOT_RECORD_OFFSET + BOOT_RECORD_LENGTH]
    )
    if boot_identity != identity:
        raise FactoryFormatError("boot metadata identity is inconsistent")
    if fram != build_fram_image(runtime_payload, identity):
        raise FactoryFormatError("F-RAM erased ranges or records are inconsistent")

    recovery_descriptor = decode_recovery_manifest(
        nor[RECOVERY_MANIFEST_OFFSET : RECOVERY_MANIFEST_OFFSET + 256]
    )
    if recovery_descriptor != descriptor:
        raise FactoryFormatError("recovery descriptor is inconsistent")
    if (
        nor[RECOVERY_IMAGE_OFFSET : RECOVERY_IMAGE_OFFSET + len(application)]
        != application
    ):
        raise FactoryFormatError("recovery application is inconsistent")
    if nor != build_nor_image(descriptor, application):
        raise FactoryFormatError("NOR erased ranges or recovery content are inconsistent")

    artifacts = {
        "application.bin": application,
        "bootloader.bin": bootloader,
        "descriptor.bin": descriptor,
        "firmware_trust_store_config.h": header,
        "fram.bin": fram,
        "nor.bin": nor,
    }
    expected_manifest = _manifest(
        artifacts,
        runtime,
        identity,
        keys,
        bundle.descriptor.signing_key_id,
    )
    if manifest != expected_manifest:
        raise FactoryFormatError("manifest does not match derived package facts")
    plan = _load_json(directory / "programming-plan.json", "programming plan")
    if plan != _programming_plan(expected_manifest):
        raise FactoryFormatError("programming plan is inconsistent")
    return expected_manifest
