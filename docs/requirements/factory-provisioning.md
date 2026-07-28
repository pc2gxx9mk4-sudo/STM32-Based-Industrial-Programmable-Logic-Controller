# Factory Provisioning and Release Package Requirements

## Problem Statement

The firmware now has frozen runtime-configuration, boot-metadata, signed-image,
and recovery formats, but no deterministic release tool can assemble the
external-memory and build-time trust artifacts required by a relocated
production image. Hand-editing binary media or public-key C arrays would be
error-prone and could produce a controller that boots with mixed identity,
address, calibration, or trust data.

## Scope

In scope:

- offline public-key trust-header generation for both application and
  bootloader builds;
- deterministic factory package creation from a signed update bundle, a
  bootloader binary, reviewed runtime JSON, and the same public keys;
- exact 32 KiB F-RAM and 16 MiB SPI-NOR programmer images;
- initial CONFIRMED boot metadata and a signed confirmed-recovery image;
- Cortex-M vector, image identity, signature, CRC, SHA-256, layout, and
  cross-artifact validation;
- a machine-readable manifest and explicit programming/verification plan;
- read-only package inspection and complete host fault-injection tests.

Out of scope:

- generating, storing, copying, or transmitting a private key;
- programming a real MCU, F-RAM, NOR, option bytes, serial number, or
  certificate;
- changing GPIO, ADC, timers, CubeMX, board pins, or live firmware state;
- claiming factory/HIL qualification without fitted production hardware and
  an approved external programmer;
- replacing the existing signed descriptor/bundle tool or CAN downloader;
- key revocation, HSM integration, production database/MES integration, or
  per-unit secrets.

## Functional Requirements

| ID | Requirement |
|---|---|
| FPR-001 | The tool shall use explicit little-endian encoders and shall not serialize Python or C object memory layouts. |
| FPR-002 | `render-trust` shall accept 1–4 public Ed25519 PEM keys with unique IDs 1–254 and a nonzero product target ID, and shall generate one deterministic English C header. |
| FPR-003 | Public-key inputs shall be parsed as public keys. A private-key file shall not be accepted as a trust input. |
| FPR-004 | The checked-in default firmware shall retain zero trusted keys and fail closed. A CMake option shall place a generated trust-header directory before the default include directory for both application and bootloader builds. |
| FPR-005 | `package` shall require an existing generated trust header, the matching public-key specifications, a structurally valid signed update bundle, a bootloader binary, and reviewed runtime JSON. |
| FPR-006 | The descriptor signature shall verify with the configured key ID before any output directory is published. Bundle CRC32, image CRC32, SHA-256, target ID, release counter, and exact length shall agree. |
| FPR-007 | The application binary shall be 8–458,752 bytes, have an 8-byte-aligned MSP in `0x20000000–0x20020000`, and a Thumb reset handler inside `0x08010000 + image_length`. |
| FPR-008 | The bootloader binary shall be 8–65,536 bytes, have an 8-byte-aligned MSP in SRAM, and a Thumb reset handler inside `0x08000000 + image_length`. |
| FPR-009 | Runtime JSON shall map exactly to runtime schema 1 and either the reviewed one-channel STM32F446RE development profile or the ordered two-channel STM32F446VE custom-PCB profile. Unknown keys, non-integers, booleans-as-integers, wrong channel order/count/unit, and out-of-range values shall be rejected. |
| FPR-010 | `fram.bin` shall be exactly 32,768 bytes, erased to `0xFF` except configuration slot A generation 1 and boot-metadata record 0 generation 1. |
| FPR-011 | Configuration slot A shall contain schema 1, the exact 84-byte runtime payload, both ISO-HDLC CRC32 values, and the commit marker. Slot B and all unrelated/reserved areas shall remain erased. |
| FPR-012 | Initial boot metadata shall be CONFIRMED, have zero trial attempts, no candidate, no recovery flag, and an identity exactly matching the signed application descriptor. |
| FPR-013 | `nor.bin` shall be exactly 16,777,216 bytes, erased to `0xFF` except the format-1 recovery manifest at `0x100000` and the exact application bytes at `0x101000`. Staging slots shall remain erased. |
| FPR-014 | The recovery manifest shall copy the signed descriptor fields, use generation 1, zero every reserved byte, cover bytes 0–247 with ISO-HDLC CRC32, and place `CMIT` last in the programmer image. |
| FPR-015 | The package shall include byte-identical `application.bin`, `bootloader.bin`, `descriptor.bin`, and `firmware_trust_store_config.h`, plus deterministic `manifest.json` and `programming-plan.json`. |
| FPR-016 | `manifest.json` shall contain format versions, product/release identity, runtime values, public-key IDs/fingerprints, artifact lengths/SHA-256 values, target addresses, media offsets, and no absolute paths, private data, timestamps, or nondeterministic values. |
| FPR-017 | `programming-plan.json` shall require build-time trust-header equality, external-memory write/readback/hash verification, MCU part/Flash identification, exact bootloader/application addresses, safe-output fixture state, option-byte review as a separate release gate, and post-program read-only diagnostics. |
| FPR-018 | Package creation shall refuse an existing destination and shall publish a complete directory only after every artifact and self-inspection succeeds. |
| FPR-019 | `inspect` shall be read-only and independently decode all frozen records, verify artifact hashes, signature, vectors, erased ranges, cross-artifact identity, trust-header bytes, and plan/manifest consistency. |
| FPR-020 | File reads shall be size-bounded, writes shall use a private temporary directory and atomic rename, and errors shall not leave a destination that appears complete. |
| FPR-021 | The tool shall use Python 3.10+ standard-library code plus a caller-selected OpenSSL executable; no network or optional runtime package shall be required. |
| FPR-022 | Error messages and generated code/documentation shall be English and shall not print key material beyond public-key ID and SHA-256 fingerprint. |

## Safety and Release Requirements

| ID | Requirement |
|---|---|
| FPR-023 | No tool command in this feature shall open a serial port, CAN adapter, ST-Link, external programmer, or target device. |
| FPR-024 | A generated package is manufacturing input, not evidence that a board was programmed, booted, or electrically safe. |
| FPR-025 | The plan shall program/verify external recovery/configuration media and provisioned-trust firmware under a reset-held, output-disabled fixture before allowing normal boot. Exact order remains subject to programmer and PCB review. |
| FPR-026 | Production option-byte readout protection, write protection, key ceremony, per-unit traceability, and destructive power-cut tests shall remain explicit RELEASE/HIL REQUIRED gates. |
| FPR-027 | The repository shall never contain a production private key or a generated production package containing confidential per-unit data. |

## Interfaces

```text
factory_provision.py render-trust ...
factory_provision.py package ...
factory_provision.py inspect <package-directory> ...
```

The runtime JSON top level is exactly:

```json
{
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
      "stale_timeout_ms": 100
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
      "stale_timeout_ms": 100
    }
  ]
}
```

## Acceptance Criteria

- requirements, design, and complete test matrix are committed before code;
- C and Python golden vectors agree at every configuration, boot-metadata, and
  recovery-manifest offset;
- deterministic repeated package generation is byte-identical;
- all malformed input, mismatch, path, overwrite, and corruption cases fail
  before publishing a package or are rejected by read-only inspection;
- generated trust configuration builds both relocated application and
  bootloader with warnings enabled and exact ELF gates;
- zero-key default builds and all existing 40 CTest tests remain passing;
- no real storage/programming action and no CubeMX change occurs.

## Assumptions and Open Questions

- The factory programmer vendor and its project-file format will be selected
  during PCB/HIL planning; raw full-device images and explicit offsets avoid
  coupling this feature to a vendor.
- A production release ceremony will provide public keys and a separately
  signed application bundle. Test-only ephemeral keys are permitted only in
  temporary host-test directories.
- Per-unit serials/certificates are deliberately excluded until identity and
  backend requirements exist.
- The legacy `stm32f446re-lqfp64-v1` profile remains accepted for development
  packages; production packages for the purchased PCB use
  `stm32f446ve-lqfp100-v1` and identify `STM32F446VET6` in the programming plan.
