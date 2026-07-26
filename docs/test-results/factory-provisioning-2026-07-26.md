# Factory Provisioning Regression — 2026-07-26

## Record

| Field | Value |
|---|---|
| Date/time | 2026-07-26 14:25 EDT |
| Branch | `feature/factory-provisioning` |
| Revision | Working tree based on `39bbb4c` |
| Development target | NUCLEO-F446RE profile; no board connected for this run |
| Production firmware target | STM32F446 family, 512 KiB Flash and 128 KiB SRAM |
| Host | macOS, Python 3.13.7, OpenSSL 3.6.2, CMake 4.4.0, Ninja 1.13.2 |
| Cross compiler | Arm GNU Toolchain 15.2.Rel1 |
| Safety state | Host/build only; no serial, CAN adapter, ST-Link, programmer, GPIO, or CubeMX operation |

## Scope

This run revalidated the complete repository software baseline after the
procured `FM25V02A-G` identity and configurable public firmware-trust header
were added. Ephemeral Ed25519 keys and the generated package existed only
under `/private/tmp`; no private key, signed release, or generated media image
was added to the repository.

## Commands

The focused factory tests and complete host suite were rebuilt and executed:

```text
PYTHONPATH=tools/factory_provision python3 -m unittest discover \
  -s tools/factory_provision/tests -t tools/factory_provision -v

cmake -S firmware/Industrial_Controller/tests/host \
  -B firmware/Industrial_Controller/build-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build firmware/Industrial_Controller/build-host --target clean
cmake --build firmware/Industrial_Controller/build-host
ctest --test-dir firmware/Industrial_Controller/build-host --output-on-failure
```

Five fresh ARM build directories covered:

```text
default direct application:        Debug,   0x08000000 + 0x00080000
default relocated application:     Release, 0x08010000 + 0x00070000
default bootloader:                Release, 0x08000000 + 0x00010000
provisioned relocated application: Release, same application partition
provisioned bootloader:             Release, same boot partition
```

Every ELF was checked with `tools/firmware/check_elf_layout.py`. The
provisioned builds used the same generated public-only
`firmware_trust_store_config.h`. Their real binaries were signed with an
ephemeral Ed25519 key, assembled into an update bundle, packaged, and then
independently inspected by `factory_provision.py inspect`.

## Actual Results

```text
Factory Python tests: 16 tests, PASS
Complete clean CTest: 42/42, PASS
git diff --check: PASS
CanService_TryReceive production ownership: CanDispatcher only, PASS

Default direct layout:        PASS, span 189336 bytes
Default relocated layout:     PASS, span  97624 bytes
Default bootloader layout:    PASS, span  34820 bytes
Provisioned relocated layout: PASS, span  97664 bytes
Provisioned bootloader layout: PASS, span  34852 bytes

Generated provisioned trust symbols:
application firmware_trusted_keys: 34 bytes
bootloader  firmware_trusted_keys: 34 bytes

Factory package creation: PASS
Independent read-only inspection: PASS
```

Build sizes:

| Artifact | Text | Data | BSS | Partition result |
|---|---:|---:|---:|---|
| Default direct application | 189,224 | 100 | 13,936 | PASS, 512 KiB |
| Default relocated application | 97,508 | 100 | 13,936 | PASS, 448 KiB |
| Default bootloader | 34,768 | 44 | 8,776 | PASS, 64 KiB |
| Provisioned relocated application | 97,548 | 100 | 13,936 | PASS, 448 KiB |
| Provisioned bootloader | 34,800 | 44 | 8,776 | PASS, 64 KiB |

ELF SHA-256 values:

```text
11a7c9b8f282838f3a9dea413e6c60731a51df7b7cd6e78050d6758ec9710d63  default-direct
0257e7a2042d29d91f518b0d91ece07e311561fa4b820f1437de25cb30331705  default-relocated
eb363e5caa6846ea03e3ceb33f367af5685c75bd4fc88268865181a5e8448ed8  default-bootloader
cc2eeb8d5a226a20b0bab70668a436580e60a894625c520e69a5b61e7679bf7f  provisioned-relocated
1f6b37eb09ddbba5e0ba39d1f6d3ecab4ba4e8c95555527b1bbf759070f7cd1e  provisioned-bootloader
```

Generated media SHA-256 values from the temporary package:

```text
20a68c000bdc4d99c664c6763c6fdb03652b0b00900fa3b5a74c389046d86378  fram.bin
95ddc274afd803f431e4c90d6c0263fac64b2a1131fd827a8a36e0035b68d202  nor.bin
```

## Target Execution

No `/dev/cu.usbmodem*` device was present. Flash, UART, internal CAN loopback,
and GPIO inspection were therefore **NOT RUN** in this execution. Earlier
target evidence remains preserved in the module-specific 2026-07-18 records,
but it is not presented as evidence for the final LQFP100 custom PCB.

## Result

Software/build result: **PASS** for the current checked-in NUCLEO-generated
hardware profile and factory-package implementation.

The following are not software PASS claims:

- the final STM32F446VET6 LQFP100 CubeMX-generated hardware profile;
- two-channel analog, four digital-input, two protected-output, or eight-PWM
  target integration;
- physical F-RAM/NOR programming and interruption recovery;
- production signing-key ceremony, option bytes, HSM/MES, or traceability; and
- external CAN, RS-485, EMC, thermal, and loaded-output behavior.

These remain custom-profile integration, HIL, or release-process gates.
