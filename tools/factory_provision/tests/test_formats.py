"""Golden binary-format and strict runtime-schema tests."""

from __future__ import annotations

import copy
import json
import struct
import unittest

from industrial_factory.formats import (
    BOOT_RECORD_LENGTH,
    CONFIG_PAYLOAD_LENGTH,
    CONFIG_SLOT_SIZE,
    FactoryFormatError,
    ImageIdentity,
    crc32,
    decode_boot_record,
    decode_configuration_slot,
    decode_recovery_manifest,
    encode_boot_record,
    encode_configuration_slot,
    encode_recovery_manifest,
    encode_runtime_payload,
    parse_runtime_json,
    validate_vectors,
)

from .helpers import TARGET_ID, custom_runtime_values, image, runtime_values


def encoded_runtime(value: dict[str, object]) -> bytes:
    return json.dumps(value, sort_keys=True).encode("utf-8")


class FactoryFormatTest(unittest.TestCase):
    def test_runtime_payload_exact_offsets(self) -> None:
        normalized = parse_runtime_json(encoded_runtime(runtime_values()))
        payload = encode_runtime_payload(normalized)
        self.assertEqual(len(payload), CONFIG_PAYLOAD_LENGTH)
        self.assertEqual(payload[:20].hex(), "5243464701005400010101006400f401e8030000")
        self.assertEqual(payload[20:52].hex(),
            "0000ff0fe40c0000ff0f000000000000f4010000f00a00006400000064000000")
        self.assertEqual(payload[52:], bytes(32))

    def test_configuration_slot_golden_and_round_trip(self) -> None:
        payload = encode_runtime_payload(
            parse_runtime_json(encoded_runtime(runtime_values()))
        )
        slot = encode_configuration_slot(payload)
        self.assertEqual(len(slot), CONFIG_SLOT_SIZE)
        self.assertEqual(slot[:16].hex(), "49434647010018000100000001005400")
        self.assertEqual(struct.unpack_from("<I", slot, 16)[0], crc32(payload))
        self.assertEqual(struct.unpack_from("<I", slot, 20)[0], crc32(slot[:20]))
        self.assertEqual(slot[108:252], bytes([0xFF]) * 144)
        self.assertEqual(slot[252:].hex(), "3cc35aa5")
        self.assertEqual(decode_configuration_slot(slot), payload)

    def test_custom_runtime_payload_exact_offsets(self) -> None:
        normalized = parse_runtime_json(
            encoded_runtime(custom_runtime_values())
        )
        payload = encode_runtime_payload(normalized)
        self.assertEqual(len(payload), CONFIG_PAYLOAD_LENGTH)
        self.assertEqual(payload[10], 2)
        self.assertEqual(payload[20], 0)
        self.assertEqual(payload[52], 1)
        self.assertEqual(struct.unpack_from("<H", payload, 22)[0], 4095)
        self.assertEqual(struct.unpack_from("<I", payload, 24)[0], 13200)
        self.assertEqual(struct.unpack_from("<i", payload, 36)[0], 0)
        self.assertEqual(struct.unpack_from("<i", payload, 40)[0], 10500)
        self.assertEqual(struct.unpack_from("<H", payload, 54)[0], 4095)
        self.assertEqual(struct.unpack_from("<I", payload, 56)[0], 27500)
        self.assertEqual(struct.unpack_from("<i", payload, 68)[0], 3600)
        self.assertEqual(struct.unpack_from("<i", payload, 72)[0], 21000)

    def test_custom_runtime_channel_rules_and_count(self) -> None:
        base = custom_runtime_values()
        parse_runtime_json(encoded_runtime(base))
        cases = [
            (0, "gain_numerator", 10560, 15840),
            (0, "offset", -1320, 1320),
            (0, "normal_min", 0, 1000),
            (0, "normal_max", 9000, 12000),
            (1, "gain_numerator", 22000, 33000),
            (1, "offset", -2750, 2750),
            (1, "normal_min", 0, 6000),
            (1, "normal_max", 18000, 25000),
        ]
        for channel, field, minimum, maximum in cases:
            for value, accepted in (
                (minimum - 1, False),
                (minimum, True),
                (maximum, True),
                (maximum + 1, False),
            ):
                with self.subTest(channel=channel, field=field, value=value):
                    candidate = copy.deepcopy(base)
                    candidate["analog_channels"][channel][field] = value
                    if accepted:
                        parse_runtime_json(encoded_runtime(candidate))
                    else:
                        with self.assertRaises(FactoryFormatError):
                            parse_runtime_json(encoded_runtime(candidate))

        wrong_count = copy.deepcopy(base)
        wrong_count["analog_channels"] = wrong_count["analog_channels"][:1]
        with self.assertRaises(FactoryFormatError):
            parse_runtime_json(encoded_runtime(wrong_count))

        wrong_unit = copy.deepcopy(base)
        wrong_unit["analog_channels"][1]["unit"] = "millivolts"
        with self.assertRaises(FactoryFormatError):
            parse_runtime_json(encoded_runtime(wrong_unit))

    def test_boot_and_recovery_golden_round_trip(self) -> None:
        descriptor = bytes((index * 7 + 1) & 0xFF for index in range(114))
        identity = ImageIdentity(
            TARGET_ID,
            7,
            1024,
            0x89ABCDEF,
            bytes(range(32)),
        )
        record = encode_boot_record(identity)
        self.assertEqual(len(record), BOOT_RECORD_LENGTH)
        self.assertEqual(record[:20].hex(), "424d5431010080000100000001000300ff000000")
        self.assertEqual(record[20:48].hex(),
            "314e43490700000007000000000000000000000000040000efcdab89")
        self.assertEqual(record[48:80], bytes(range(32)))
        self.assertEqual(record[80:120], bytes(40))
        self.assertEqual(struct.unpack_from("<I", record, 120)[0], crc32(record[:120]))
        self.assertEqual(record[124:], b"CMIT")
        self.assertEqual(decode_boot_record(record), identity)

        recovery = encode_recovery_manifest(descriptor)
        self.assertEqual(recovery[:12].hex(), "524356310100000101000000")
        self.assertEqual(recovery[12:14], descriptor[:2])
        self.assertEqual(recovery[16:128], descriptor[2:])
        self.assertEqual(recovery[128:248], bytes(120))
        self.assertEqual(struct.unpack_from("<I", recovery, 248)[0], crc32(recovery[:248]))
        self.assertEqual(recovery[252:], b"CMIT")
        self.assertEqual(decode_recovery_manifest(recovery), descriptor)

    def test_runtime_schema_and_every_numeric_boundary(self) -> None:
        base = runtime_values()
        cases = [
            (("can_node_id",), 1, 31),
            (("modbus_unit_address",), 1, 247),
            (("status_telemetry_period_ms",), 50, 1000),
            (("analog_telemetry_period_ms",), 100, 5000),
            (("diagnostic_telemetry_period_ms",), 500, 10000),
            (("analog_channels", 0, "gain_numerator"), 2640, 3960),
            (("analog_channels", 0, "offset"), -330, 330),
            (("analog_channels", 0, "normal_min"), 0, 1000),
            (("analog_channels", 0, "normal_max"), 2500, 3300),
            (("analog_channels", 0, "confirmation_ms"), 50, 1000),
            (("analog_channels", 0, "stale_timeout_ms"), 50, 1000),
        ]
        for path, minimum, maximum in cases:
            for value, accepted in (
                (minimum - 1, False),
                (minimum, True),
                (maximum, True),
                (maximum + 1, False),
            ):
                with self.subTest(path=path, value=value):
                    candidate = copy.deepcopy(base)
                    target = candidate
                    for component in path[:-1]:
                        target = target[component]
                    target[path[-1]] = value
                    if accepted:
                        parse_runtime_json(encoded_runtime(candidate))
                    else:
                        with self.assertRaises(FactoryFormatError):
                            parse_runtime_json(encoded_runtime(candidate))

        malformed = []
        unknown = copy.deepcopy(base)
        unknown["unknown"] = 1
        malformed.append(unknown)
        missing = copy.deepcopy(base)
        del missing["can_node_id"]
        malformed.append(missing)
        boolean = copy.deepcopy(base)
        boolean["can_node_id"] = True
        malformed.append(boolean)
        profile = copy.deepcopy(base)
        profile["profile"] = "future-profile"
        malformed.append(profile)
        count = copy.deepcopy(base)
        count["analog_channels"] = []
        malformed.append(count)
        keys = copy.deepcopy(base)
        keys["analog_channels"][0]["unknown"] = 1
        malformed.append(keys)
        order = copy.deepcopy(base)
        order["analog_channels"][0]["normal_min"] = 2800
        malformed.append(order)
        for index, candidate in enumerate(malformed):
            with self.subTest(malformed=index):
                with self.assertRaises(FactoryFormatError):
                    parse_runtime_json(encoded_runtime(candidate))

    def test_fixed_adc_fields_and_vectors(self) -> None:
        for field, values in (
            ("adc_max_raw", (4094, 4095, 4096)),
            ("gain_denominator", (4094, 4095, 4096)),
        ):
            for value in values:
                candidate = runtime_values()
                candidate["analog_channels"][0][field] = value
                if value == 4095:
                    parse_runtime_json(encoded_runtime(candidate))
                else:
                    with self.assertRaises(FactoryFormatError):
                        parse_runtime_json(encoded_runtime(candidate))

        valid = image(0x08010000, 64, 5)
        validate_vectors(valid, 0x08010000, 0x70000, "application")
        mutations = []
        bad_msp = bytearray(valid)
        struct.pack_into("<I", bad_msp, 0, 0x20000004)
        mutations.append(bytes(bad_msp))
        even_reset = bytearray(valid)
        struct.pack_into("<I", even_reset, 4, 0x08010008)
        mutations.append(bytes(even_reset))
        outside_reset = bytearray(valid)
        struct.pack_into("<I", outside_reset, 4, 0x08010101)
        mutations.append(bytes(outside_reset))
        for mutation in mutations:
            with self.assertRaises(FactoryFormatError):
                validate_vectors(mutation, 0x08010000, 0x70000, "application")


if __name__ == "__main__":
    unittest.main()
