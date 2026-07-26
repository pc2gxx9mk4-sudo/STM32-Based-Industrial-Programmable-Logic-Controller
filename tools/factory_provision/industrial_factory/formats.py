"""Exact binary formats shared by factory package creation and inspection."""

from __future__ import annotations

from dataclasses import dataclass
import json
import struct
import zlib

FRAM_SIZE = 32_768
NOR_SIZE = 16_777_216
CONFIG_SLOT_SIZE = 256
CONFIG_PAYLOAD_LENGTH = 84
BOOT_RECORD_OFFSET = 0x0800
BOOT_RECORD_LENGTH = 128
RECOVERY_MANIFEST_OFFSET = 0x100000
RECOVERY_IMAGE_OFFSET = 0x101000
APPLICATION_ORIGIN = 0x08010000
APPLICATION_MAX_LENGTH = 0x00070000
BOOTLOADER_ORIGIN = 0x08000000
BOOTLOADER_MAX_LENGTH = 0x00010000
SRAM_ORIGIN = 0x20000000
SRAM_END = 0x20020000

RUNTIME_PROFILE_DEVELOPMENT = "stm32f446re-lqfp64-v1"
RUNTIME_PROFILE_CUSTOM = "stm32f446ve-lqfp100-v1"
RUNTIME_PROFILE_RULES: dict[str, tuple[dict[str, object], ...]] = {
    RUNTIME_PROFILE_DEVELOPMENT: (
        {
            "unit": "millivolts",
            "gain_numerator": (2640, 3960),
            "offset": (-330, 330),
            "normal_min": (0, 1000),
            "normal_max": (2500, 3300),
        },
    ),
    RUNTIME_PROFILE_CUSTOM: (
        {
            "unit": "millivolts",
            "gain_numerator": (10560, 15840),
            "offset": (-1320, 1320),
            "normal_min": (0, 1000),
            "normal_max": (9000, 12000),
        },
        {
            "unit": "microamps",
            "gain_numerator": (22000, 33000),
            "offset": (-2750, 2750),
            "normal_min": (0, 6000),
            "normal_max": (18000, 25000),
        },
    ),
}
RUNTIME_PROFILE_MCUS = {
    RUNTIME_PROFILE_DEVELOPMENT: "STM32F446RET6",
    RUNTIME_PROFILE_CUSTOM: "STM32F446VET6",
}
RUNTIME_KEYS = {
    "profile",
    "can_node_id",
    "modbus_unit_address",
    "status_telemetry_period_ms",
    "analog_telemetry_period_ms",
    "diagnostic_telemetry_period_ms",
    "analog_channels",
}
CHANNEL_KEYS = {
    "unit",
    "adc_max_raw",
    "gain_numerator",
    "gain_denominator",
    "offset",
    "normal_min",
    "normal_max",
    "confirmation_ms",
    "stale_timeout_ms",
}


class FactoryFormatError(ValueError):
    """Raised when an input violates a frozen factory format."""


@dataclass(frozen=True, slots=True)
class ImageIdentity:
    """Signed application identity copied across factory artifacts."""

    product_id: int
    release_counter: int
    image_length: int
    image_crc32: int
    image_sha256: bytes


def crc32(data: bytes) -> int:
    """Return CRC-32/ISO-HDLC using the firmware-compatible parameters."""

    return zlib.crc32(data) & 0xFFFF_FFFF


def _integer(mapping: dict[str, object], key: str) -> int:
    value = mapping.get(key)
    if type(value) is not int:
        raise FactoryFormatError(f"{key} must be an integer")
    return value


def _bounded(value: int, minimum: int, maximum: int, label: str) -> int:
    if not minimum <= value <= maximum:
        raise FactoryFormatError(
            f"{label} must be in the range {minimum}..{maximum}"
        )
    return value


def parse_runtime_json(raw: bytes) -> dict[str, object]:
    """Parse and normalize one exact reviewed runtime hardware profile."""

    if len(raw) > 16_384:
        raise FactoryFormatError("runtime JSON exceeds 16384 bytes")
    try:
        value = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise FactoryFormatError(f"runtime JSON is invalid: {error}") from error
    if type(value) is not dict or set(value) != RUNTIME_KEYS:
        raise FactoryFormatError("runtime JSON top-level keys are not exact")
    profile = value["profile"]
    if type(profile) is not str or profile not in RUNTIME_PROFILE_RULES:
        raise FactoryFormatError("runtime profile is not supported")
    rules = RUNTIME_PROFILE_RULES[profile]

    channels = value["analog_channels"]
    if type(channels) is not list or len(channels) != len(rules):
        raise FactoryFormatError(
            f"runtime profile requires exactly {len(rules)} analog channels"
        )
    normalized_channels: list[dict[str, object]] = []
    for index, (channel, rule) in enumerate(zip(channels, rules, strict=True)):
        label = f"analog_channels[{index}]"
        if type(channel) is not dict or set(channel) != CHANNEL_KEYS:
            raise FactoryFormatError(f"{label} keys are not exact")
        if channel["unit"] != rule["unit"]:
            raise FactoryFormatError(
                f"{label} unit must be {rule['unit']}"
            )
        gain_minimum, gain_maximum = rule["gain_numerator"]
        offset_minimum, offset_maximum = rule["offset"]
        normal_minimum_min, normal_minimum_max = rule["normal_min"]
        normal_maximum_min, normal_maximum_max = rule["normal_max"]
        normalized_channel: dict[str, object] = {
            "unit": rule["unit"],
            "adc_max_raw": _bounded(
                _integer(channel, "adc_max_raw"),
                4095,
                4095,
                f"{label}.adc_max_raw",
            ),
            "gain_numerator": _bounded(
                _integer(channel, "gain_numerator"),
                gain_minimum,
                gain_maximum,
                f"{label}.gain_numerator",
            ),
            "gain_denominator": _bounded(
                _integer(channel, "gain_denominator"),
                4095,
                4095,
                f"{label}.gain_denominator",
            ),
            "offset": _bounded(
                _integer(channel, "offset"),
                offset_minimum,
                offset_maximum,
                f"{label}.offset",
            ),
            "normal_min": _bounded(
                _integer(channel, "normal_min"),
                normal_minimum_min,
                normal_minimum_max,
                f"{label}.normal_min",
            ),
            "normal_max": _bounded(
                _integer(channel, "normal_max"),
                normal_maximum_min,
                normal_maximum_max,
                f"{label}.normal_max",
            ),
            "confirmation_ms": _bounded(
                _integer(channel, "confirmation_ms"),
                50,
                1000,
                f"{label}.confirmation_ms",
            ),
            "stale_timeout_ms": _bounded(
                _integer(channel, "stale_timeout_ms"),
                50,
                1000,
                f"{label}.stale_timeout_ms",
            ),
        }
        if normalized_channel["normal_min"] >= normalized_channel["normal_max"]:
            raise FactoryFormatError(
                f"{label}.normal_min must be less than normal_max"
            )
        normalized_channels.append(normalized_channel)

    return {
        "profile": profile,
        "can_node_id": _bounded(
            _integer(value, "can_node_id"), 1, 31, "can_node_id"
        ),
        "modbus_unit_address": _bounded(
            _integer(value, "modbus_unit_address"),
            1,
            247,
            "modbus_unit_address",
        ),
        "status_telemetry_period_ms": _bounded(
            _integer(value, "status_telemetry_period_ms"),
            50,
            1000,
            "status_telemetry_period_ms",
        ),
        "analog_telemetry_period_ms": _bounded(
            _integer(value, "analog_telemetry_period_ms"),
            100,
            5000,
            "analog_telemetry_period_ms",
        ),
        "diagnostic_telemetry_period_ms": _bounded(
            _integer(value, "diagnostic_telemetry_period_ms"),
            500,
            10000,
            "diagnostic_telemetry_period_ms",
        ),
        "analog_channels": normalized_channels,
    }


def encode_runtime_payload(configuration: dict[str, object]) -> bytes:
    """Encode runtime-configuration payload schema 1."""

    channels = configuration["analog_channels"]
    if type(channels) is not list or not 1 <= len(channels) <= 2:
        raise FactoryFormatError("normalized analog channels are invalid")
    payload = bytearray(CONFIG_PAYLOAD_LENGTH)
    struct.pack_into("<4sHH", payload, 0, b"RCFG", 1, CONFIG_PAYLOAD_LENGTH)
    payload[8] = int(configuration["can_node_id"])
    payload[9] = int(configuration["modbus_unit_address"])
    payload[10] = len(channels)
    struct.pack_into(
        "<HHH",
        payload,
        12,
        int(configuration["status_telemetry_period_ms"]),
        int(configuration["analog_telemetry_period_ms"]),
        int(configuration["diagnostic_telemetry_period_ms"]),
    )
    for index, channel in enumerate(channels):
        if type(channel) is not dict:
            raise FactoryFormatError("normalized analog channel is invalid")
        offset = 20 + (32 * index)
        payload[offset] = 0 if channel["unit"] == "millivolts" else 1
        struct.pack_into(
            "<HIIiiiII",
            payload,
            offset + 2,
            int(channel["adc_max_raw"]),
            int(channel["gain_numerator"]),
            int(channel["gain_denominator"]),
            int(channel["offset"]),
            int(channel["normal_min"]),
            int(channel["normal_max"]),
            int(channel["confirmation_ms"]),
            int(channel["stale_timeout_ms"]),
        )
    return bytes(payload)


def encode_configuration_slot(payload: bytes, generation: int = 1) -> bytes:
    """Encode one committed persistent-configuration slot."""

    if len(payload) != CONFIG_PAYLOAD_LENGTH or generation != 1:
        raise FactoryFormatError("configuration slot input is invalid")
    slot = bytearray([0xFF]) * CONFIG_SLOT_SIZE
    header = bytearray(24)
    struct.pack_into(
        "<4sHHIHHI",
        header,
        0,
        b"ICFG",
        1,
        24,
        generation,
        1,
        len(payload),
        crc32(payload),
    )
    struct.pack_into("<I", header, 20, crc32(header[:20]))
    slot[:24] = header
    slot[24 : 24 + len(payload)] = payload
    struct.pack_into("<I", slot, 252, 0xA55AC33C)
    return bytes(slot)


def decode_configuration_slot(slot: bytes) -> bytes:
    """Validate one factory configuration slot and return its payload."""

    if len(slot) != CONFIG_SLOT_SIZE:
        raise FactoryFormatError("configuration slot length is invalid")
    if slot[:4] != b"ICFG" or struct.unpack_from("<HH", slot, 4) != (1, 24):
        raise FactoryFormatError("configuration slot header is invalid")
    generation, schema, length, payload_crc, header_crc = struct.unpack_from(
        "<IHHII", slot, 8
    )
    if generation != 1 or schema != 1 or length != CONFIG_PAYLOAD_LENGTH:
        raise FactoryFormatError("configuration slot identity is invalid")
    if header_crc != crc32(slot[:20]):
        raise FactoryFormatError("configuration header CRC32 is invalid")
    payload = slot[24 : 24 + length]
    if payload_crc != crc32(payload):
        raise FactoryFormatError("configuration payload CRC32 is invalid")
    if slot[24 + length : 252] != bytes([0xFF]) * (228 - length):
        raise FactoryFormatError("configuration unused bytes are not erased")
    if struct.unpack_from("<I", slot, 252)[0] != 0xA55AC33C:
        raise FactoryFormatError("configuration commit marker is invalid")
    return bytes(payload)


def encode_boot_record(identity: ImageIdentity, generation: int = 1) -> bytes:
    """Encode the first CONFIRMED boot-metadata record."""

    _validate_identity(identity)
    if generation != 1:
        raise FactoryFormatError("boot metadata generation is invalid")
    record = bytearray(BOOT_RECORD_LENGTH)
    struct.pack_into("<4sHHI", record, 0, b"BMT1", 1, 128, generation)
    record[12:17] = bytes((1, 0, 3, 0, 0xFF))
    struct.pack_into(
        "<IIIIIII",
        record,
        20,
        identity.product_id,
        identity.release_counter,
        identity.release_counter,
        0,
        0,
        identity.image_length,
        identity.image_crc32,
    )
    record[48:80] = identity.image_sha256
    struct.pack_into("<I", record, 120, crc32(record[:120]))
    record[124:128] = b"CMIT"
    return bytes(record)


def decode_boot_record(record: bytes) -> ImageIdentity:
    """Validate the factory CONFIRMED boot record and return its identity."""

    if len(record) != BOOT_RECORD_LENGTH:
        raise FactoryFormatError("boot metadata record length is invalid")
    if record[:4] != b"BMT1" or struct.unpack_from("<HHI", record, 4) != (1, 128, 1):
        raise FactoryFormatError("boot metadata fixed header is invalid")
    if record[12:17] != bytes((1, 0, 3, 0, 0xFF)):
        raise FactoryFormatError("boot metadata CONFIRMED state is invalid")
    if record[17:20] != bytes(3) or record[80:120] != bytes(40):
        raise FactoryFormatError("boot metadata reserved/candidate data is invalid")
    target, confirmed, active, candidate_generation, candidate = struct.unpack_from(
        "<IIIII", record, 20
    )
    length, image_crc = struct.unpack_from("<II", record, 40)
    if confirmed != active or candidate_generation != 0 or candidate != 0:
        raise FactoryFormatError("boot metadata identity state is invalid")
    if struct.unpack_from("<I", record, 120)[0] != crc32(record[:120]):
        raise FactoryFormatError("boot metadata CRC32 is invalid")
    if record[124:128] != b"CMIT":
        raise FactoryFormatError("boot metadata commit marker is invalid")
    identity = ImageIdentity(target, confirmed, length, image_crc, record[48:80])
    _validate_identity(identity)
    return identity


def encode_recovery_manifest(descriptor: bytes, generation: int = 1) -> bytes:
    """Encode recovery format 1 from an exact signed descriptor."""

    if len(descriptor) != 114 or generation != 1:
        raise FactoryFormatError("recovery descriptor/generation is invalid")
    manifest = bytearray(256)
    struct.pack_into("<4sHHI", manifest, 0, b"RCV1", 1, 256, generation)
    manifest[12] = descriptor[0]
    manifest[13] = descriptor[1]
    manifest[16:128] = descriptor[2:114]
    struct.pack_into("<I", manifest, 248, crc32(manifest[:248]))
    manifest[252:256] = b"CMIT"
    return bytes(manifest)


def decode_recovery_manifest(manifest: bytes) -> bytes:
    """Validate recovery format 1 and reconstruct its signed descriptor."""

    if len(manifest) != 256:
        raise FactoryFormatError("recovery manifest length is invalid")
    if manifest[:4] != b"RCV1" or struct.unpack_from("<HHI", manifest, 4) != (1, 256, 1):
        raise FactoryFormatError("recovery manifest fixed header is invalid")
    if manifest[14:16] != bytes(2) or manifest[128:248] != bytes(120):
        raise FactoryFormatError("recovery manifest reserved bytes are invalid")
    if struct.unpack_from("<I", manifest, 248)[0] != crc32(manifest[:248]):
        raise FactoryFormatError("recovery manifest CRC32 is invalid")
    if manifest[252:256] != b"CMIT":
        raise FactoryFormatError("recovery manifest commit marker is invalid")
    return bytes((manifest[12], manifest[13])) + manifest[16:128]


def build_fram_image(runtime_payload: bytes, identity: ImageIdentity) -> bytes:
    """Build a full erased F-RAM image with two committed owners."""

    image = bytearray([0xFF]) * FRAM_SIZE
    image[:CONFIG_SLOT_SIZE] = encode_configuration_slot(runtime_payload)
    image[BOOT_RECORD_OFFSET : BOOT_RECORD_OFFSET + BOOT_RECORD_LENGTH] = (
        encode_boot_record(identity)
    )
    return bytes(image)


def build_nor_image(descriptor: bytes, application: bytes) -> bytes:
    """Build a full erased NOR image containing confirmed recovery."""

    if not 8 <= len(application) <= APPLICATION_MAX_LENGTH:
        raise FactoryFormatError("recovery application length is invalid")
    image = bytearray([0xFF]) * NOR_SIZE
    image[RECOVERY_MANIFEST_OFFSET : RECOVERY_MANIFEST_OFFSET + 256] = (
        encode_recovery_manifest(descriptor)
    )
    image[RECOVERY_IMAGE_OFFSET : RECOVERY_IMAGE_OFFSET + len(application)] = application
    return bytes(image)


def validate_vectors(image: bytes, origin: int, maximum: int, label: str) -> None:
    """Apply the same Cortex-M vector policy as the target boot path."""

    if not 8 <= len(image) <= maximum:
        raise FactoryFormatError(f"{label} length is outside its partition")
    initial_msp, reset_handler = struct.unpack_from("<II", image, 0)
    if not SRAM_ORIGIN <= initial_msp <= SRAM_END or initial_msp % 8 != 0:
        raise FactoryFormatError(f"{label} initial MSP is invalid")
    reset_address = reset_handler & ~1
    if reset_handler & 1 == 0 or not origin <= reset_address < origin + len(image):
        raise FactoryFormatError(f"{label} reset handler is invalid")


def _validate_identity(identity: ImageIdentity) -> None:
    if (
        identity.product_id == 0
        or identity.release_counter == 0
        or not 8 <= identity.image_length <= APPLICATION_MAX_LENGTH
        or len(identity.image_sha256) != 32
        or identity.image_sha256 in (bytes(32), bytes([0xFF]) * 32)
    ):
        raise FactoryFormatError("signed image identity is invalid")
