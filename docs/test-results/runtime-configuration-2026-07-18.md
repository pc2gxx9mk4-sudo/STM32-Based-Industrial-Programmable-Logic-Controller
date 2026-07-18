# Runtime Configuration Verification — 2026-07-18

## Test Identity

- Date/time: 2026-07-18 05:24 EDT
- Branch: `feature/runtime-configuration`
- Tested implementation commit: `172f7f4`
- Base documentation commits: `2663be0`, `2075b95`
- Board: NUCLEO-F446RE, STM32 device ID `0x10006421`, 512 KiB Flash
- ST-Link: V2J47M34, serial `0670FF575380535067143052`
- Target voltage during program: 3.235 V
- UART: `/dev/cu.usbmodem1403`, 115200 8N1
- Arm toolchain: Arm GNU Toolchain 15.2.Rel1, GCC 15.2.1
- CMake: 4.4.0
- Ninja: 1.13.2

No CubeMX-generated file changed. The untracked root `AGENTS.md` was not
staged or committed.

## Commands

Static and host verification:

```text
git diff --check
cmake -E remove_directory build-clean-runtime-host
cmake -S tests/host -B build-clean-runtime-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build-clean-runtime-host
ctest --test-dir build-clean-runtime-host --output-on-failure
rg -n "CanService_TryReceive\\(" firmware/Industrial_Controller \
  --glob '!build-*/*'
```

Application build profiles:

```text
cmake -S . -B build-clean-runtime-direct -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug \
  -DSTM32_FLASH_ORIGIN=0x08000000 \
  -DSTM32_FLASH_LENGTH=0x00080000 \
  -DINDUSTRIAL_RELOCATED_APPLICATION=OFF

cmake -S . -B build-clean-runtime-relocated -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTM32_FLASH_ORIGIN=0x08010000 \
  -DSTM32_FLASH_LENGTH=0x00070000 \
  -DINDUSTRIAL_RELOCATED_APPLICATION=ON
```

The bootloader was independently configured from `bootloader/` using the
absolute application toolchain path, origin `0x08000000`, and length
`0x00010000`. Each recorded build directory was removed before configuration.

ELF gate form:

```text
python3 tools/firmware/check_elf_layout.py <elf> \
  --flash-origin <origin> --flash-length <length> \
  --vector-origin <origin>
```

Program command:

```text
openocd -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "adapter speed 1000; program \
  build-clean-runtime-direct/Industrial_Controller.elf verify reset exit"
```

The UART script sent `e`, `p`, `v`, `o`, and `g` one byte at a time with
bounded pauses. It never sent RUN, fault clear, update authorization, lease,
or nonzero-duty commands.

## Actual Results

### Static and Host Verification

- `git diff --check`: PASS
- Clean CTest: **40/40 PASS**
- Runtime configuration test: **604 assertions, zero failures**
- Exact 84-byte schema vector and all frozen little-endian offsets: PASS
- Optional and required load-result policy matrix: PASS
- Magic/version/length/reserved/unused-record rejection: PASS
- Address, period, unit, ADC, gain, denominator, signed offset, threshold,
  confirmation, and stale-time below/at/above boundaries: PASS
- Saturating diagnostic counters: PASS
- Node 1 and node 31 application/update identifier derivation: PASS
- Runtime-node protocol/telemetry/update routing: PASS
- Unit 1/247 Modbus matching and register 0x0001 reporting: PASS
- Configured analog conversion behavior: PASS
- `CanService_TryReceive()` application ownership: only `CanDispatcher`

### Clean Build and Layout

| Image | Build | Flash | RAM | ELF gate | SHA-256 |
|---|---:|---:|---:|---|---|
| Direct application, Debug | PASS | 189,056 B / 512 KiB | 14,040 B / 128 KiB | origin/vector `0x08000000`, PASS | `4326060807fe6d0545b4f325e0f3d666b039ec1bc000c0a106b5b386808c57f5` |
| Relocated application, Release | PASS | 97,416 B / 448 KiB | 14,032 B / 128 KiB | origin/vector `0x08010000`, PASS | `72cb9c567850188930974286698629d640f3e426d9f614408512f13db40e9bb2` |
| Bootloader, Release | PASS | 34,756 B / 64 KiB | 8,824 B / 128 KiB | origin/vector `0x08000000`, PASS | `08a8ca6bc06afffe81eb44105f8cd030162b2b6dde26e4412de7d4d5825881f6` |

The first bootloader configure attempt used a toolchain path relative to the
wrong source directory and failed before compilation. Reconfiguration with the
absolute toolchain path completed successfully; no source fix was required.

### Target Identification, Program, and UART

Only one ST-Link USB device and one VCP were present. OpenOCD matched the known
serial, detected Cortex-M4, device `0x10006421`, 512 KiB Flash, and programmed,
verified, and reset the direct image successfully.

The direct profile correctly treated absent F-RAM as optional degraded
defaults. It reported node 1, unit 1, periods 100/500/1000 ms, and one PA0
channel. It entered STANDBY, left the maintenance/update path locked, kept the
digital output disabled, and retained all four PWM requests, applied values,
and TIM8 compares at zero. The safe CAN protocol diagnostic passed 25/25 in
169 ms.

Raw UART evidence is preserved in
`docs/test-results/evidence/runtime-configuration-uart-2026-07-18.txt`.

## Result

Software and current-target acceptance is **PASS**. Runtime configuration is
immutable after startup, all communication consumers agree on one node/unit,
and the relocated profile fails closed when a valid record is absent.

RCF-T021–RCF-T023 remain **HIL REQUIRED** because the current NUCLEO has no
fitted F-RAM and no custom two-channel industrial analog front end. The
bootloader and relocated application were intentionally not flashed.

## Follow-up

1. Add a factory provisioning tool that creates schema-1 records, boot
   metadata, recovery media, and release trust material without embedding
   private keys in firmware.
2. Exercise required-persistence startup and torn/corrupt records on fitted
   F-RAM in a controlled fixture.
3. Apply the future two-channel adapter only after the user generates the
   reviewed custom-PCB CubeMX ADC/GPIO profile.
