# Factory Provisioning Test Result — 2026-07-18

## Record

| Field | Value |
|---|---|
| Date/time | 2026-07-18 05:51 EDT |
| Branch | `feature/factory-provisioning` |
| Revision | Working tree based on integration commit `5db7843`; factory feature not yet committed because repository-write approval was unavailable |
| Board/MCU | No target used; build target STM32F446RET6 |
| Host | macOS, Python 3.13.7, OpenSSL 3.6.2, CMake 4.4.0, Ninja 1.13.2 |
| Cross compiler | Arm GNU Toolchain 15.2.Rel1 (`arm-none-eabi-gcc` 15.2.1) |
| Safety state | Host-only; no serial, CAN, ST-Link, external programmer, GPIO, or CubeMX operation |

## Commands Executed

Factory and complete host regression:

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

Five fresh build directories were configured with the absolute GNU toolchain:

```text
default direct:       Debug,   origin 0x08000000, length 0x00080000
default relocated:    Release, origin 0x08010000, length 0x00070000
default bootloader:   Release, origin 0x08000000, length 0x00010000
provisioned relocated: Release, same application partition,
                       FIRMWARE_TRUST_CONFIG_DIR=<temporary test header>
provisioned bootloader: Release, same boot partition,
                        FIRMWARE_TRUST_CONFIG_DIR=<temporary test header>
```

Each target used `cmake --build`. Every ELF then passed:

```text
python3 tools/firmware/check_elf_layout.py <elf> \
  --flash-origin <origin> --flash-length <length> \
  --vector-origin <origin>
```

The provisioned ELFs were converted to raw binaries, the application was
signed with an ephemeral Ed25519 private key under `/private/tmp`, and the
existing update tool created its descriptor/bundle. The factory tool then ran:

```text
factory_provision.py package ... --output-dir <temporary-package>
factory_provision.py inspect ... <temporary-package>
```

No generated key or package is a repository artifact.

## Actual Output

```text
Factory Python tests: 16 tests, OK
Complete CTest: 42/42 passed

PASS default direct       partition=[0x08000000,0x08080000)
                          vector=0x08000000 span_bytes=189056
PASS default relocated    partition=[0x08010000,0x08080000)
                          vector=0x08010000 span_bytes=97416
PASS default bootloader   partition=[0x08000000,0x08010000)
                          vector=0x08000000 span_bytes=34756
PASS provisioned app      partition=[0x08010000,0x08080000)
                          vector=0x08010000 span_bytes=97448
PASS provisioned boot     partition=[0x08000000,0x08010000)
                          vector=0x08000000 span_bytes=34796

Created and self-inspected temporary factory package;
target=0x00000001 release=1.
PASS: package is internally consistent.
This read-only result is not hardware-programming evidence.
```

Build sizes from `arm-none-eabi-size`:

| Artifact | Text | Data | BSS | Partition result |
|---|---:|---:|---:|---|
| Default direct application | 188,944 | 100 | 13,936 | PASS, 512 KiB Flash |
| Default relocated application | 97,300 | 100 | 13,928 | PASS, 448 KiB Flash |
| Default bootloader | 34,704 | 44 | 8,776 | PASS, 64 KiB Flash |
| Provisioned relocated application | 97,332 | 100 | 13,928 | PASS, 448 KiB Flash |
| Provisioned bootloader | 34,744 | 44 | 8,776 | PASS, 64 KiB Flash |

ELF SHA-256 values:

```text
942d0ceb1e0beae7c1a40516f5f6a2ce31bcf7bea3428799bd5442becb4b096f  default-direct
72cb9c567850188930974286698629d640f3e426d9f614408512f13db40e9bb2  default-relocated
08a8ca6bc06afffe81eb44105f8cd030162b2b6dde26e4412de7d4d5825881f6  default-bootloader
00fd7d96a5f82f6fc4b8b5ebab998e3035b43e48f5e0b7b09bec4f2529ad9360  provisioned-relocated
f99fc627d96b65581a717b9409dc3a2bc6d1d9b17102a80f0c4935c263752d3d  provisioned-bootloader
```

The temporary package's full F-RAM and NOR SHA-256 values were respectively
`64e9d6a995e51aed9df703f13b2e0ab999c8288a521c52ab85b0e168a9d8a251`
and
`bcd9595f10e268ff6a66caf70a936d53d365d00679772e87fdab9f25e1795d5b`.

Symbol inspection proved the default relocated image had no
`firmware_trusted_keys` object, while both provisioned ELFs contained the
immutable object. The application compile command placed the generated
include directory before the checked-in fail-closed header.

## Result

Software result: **PASS**.

- Deterministic offline package assembly and independent inspection are
  complete.
- Checked-in firmware remains fail closed with zero trusted release keys.
- Provisioned application and bootloader build paths accept identical public
  trust without source edits.
- `git diff --check` passed.
- `CanDispatcher` remains the only production caller of
  `CanService_TryReceive()`.
- No CubeMX/GPIO change and no target write occurred.

## Not Run / Remaining Gates

| Activity | Status | Reason / follow-up |
|---|---|---|
| External F-RAM/NOR programmer write and readback | FACTORY HIL REQUIRED | Fitted custom PCB and approved fixture/programmer do not exist. |
| Power-cut campaign and confirmed boot | FACTORY HIL REQUIRED | Requires fitted external memories and reset-held output-disabled fixture. |
| Production key ceremony/HSM/MES | RELEASE PROCESS REQUIRED | Organizational authority and infrastructure are not defined. |
| Option-byte RDP/WRP policy | RELEASE PROCESS REQUIRED | Must be separately reviewed and recovery-tested before irreversible settings. |

No hardware PASS is claimed by this host-only module.
