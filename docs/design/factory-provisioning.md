# Factory Provisioning and Release Package Design

## Architecture Position

```text
public Ed25519 PEM keys
        -> render-trust -> generated include directory
                              |                 |
                              v                 v
                     relocated app build   bootloader build
                              |
                 signed descriptor + ICUP bundle
                              |
bootloader.bin + runtime.json + public keys + trust header
                              |
                         package builder
              +---------------+---------------+
              |               |               |
           fram.bin         nor.bin       MCU binaries
              |               |               |
              +------- manifest + plan --------+
                              |
                       read-only inspector
```

The existing update signer remains the only repository tool that accepts a
private-key path. Factory provisioning consumes public keys and an already
signed bundle. It verifies but never signs.

## Tool Layout

```text
tools/factory_provision/
  factory_provision.py
  industrial_factory/
    formats.py      exact binary encoders/decoders
    trust.py        public-key parsing, verification, header rendering
    package.py      deterministic assembly and inspection
  tests/
```

The command wrapper maps typed errors to stable nonzero exit codes. Library
functions contain no CLI/global state and are directly host-tested.

## Trust Configuration

The repository includes `firmware_trust_store_config.h` with target ID from
`firmware_version.h` and zero keys. `firmware_trust_store.c` consumes only
macros from that header. For provisioned builds, CMake option
`FIRMWARE_TRUST_CONFIG_DIR` adds an absolute generated directory with `BEFORE`
include precedence to both build targets.

The generated header contains:

- a nonzero numeric product target;
- key count 1–4;
- one aggregate initializer of algorithm, key ID, and 32 public bytes;
- product/key fingerprints in comments only.

Keys are sorted by numeric ID before rendering. Thus argument order cannot
change output. OpenSSL parses each file with `pkey -pubin`; private-key input is
not accepted through an automatic fallback.

## Runtime and Media Encoding

`formats.py` owns reusable checked encoders and decoders:

1. runtime schema-1 84-byte payload;
2. persistent-configuration 256-byte slot;
3. boot CONFIRMED 128-byte record;
4. recovery 256-byte manifest;
5. Cortex-M vector policy.

The schema-1 payload supports both frozen hardware profiles. The legacy
development profile encodes one millivolt channel and identifies
`STM32F446RET6`; the ordered custom-board profile encodes ordered millivolt and
microamp channels and identifies `STM32F446VET6`. Profile-specific count, unit,
calibration bounds, and programming-plan MCU identity are validated together.

CRC uses `zlib.crc32`, which matches CRC-32/ISO-HDLC. Every record starts from
zero for its defined fields; full media starts erased (`0xFF`). Encoders assign
each frozen offset explicitly and decoders validate fixed, reserved, semantic,
CRC, commit, and cross-field invariants.

The initial CONFIRMED record intentionally keeps `recovery_available=false`
because that flag means an in-progress install has durably verified recovery.
The factory NOR nevertheless contains an independently valid signed recovery
copy. A later update still follows the boot executor's normal recovery-create
and metadata transition sequence.

## Signature Verification

The package parser reuses the existing strict `UpdateBundle` decoder. It
selects the public key whose ID equals the descriptor key ID and runs OpenSSL
Ed25519 `pkeyutl -verify -pubin -rawin` over the exact 66-byte canonical
message. Verification occurs in a private temporary directory. Public DER is
required to be the exact 44-byte Ed25519 SubjectPublicKeyInfo form before its
last 32 bytes become firmware trust data.

## Package Transaction

```text
validate destination absent
-> load bounded inputs
-> parse keys and exact expected trust header
-> parse bundle and verify signature
-> validate target/release/application vectors
-> validate bootloader vectors
-> parse and validate runtime JSON
-> build all artifacts in sibling temporary directory
-> generate manifest hashes and programming plan
-> run the same read-only inspector on the temporary directory
-> fsync files/directories where supported
-> atomic rename temporary directory to destination
```

No `--force` package replacement is provided. An operator must choose a new
destination or deliberately remove/archive an old package outside this tool.

## Artifact Layout

| File | Exact role |
|---|---|
| `bootloader.bin` | Byte-identical validated 64 KiB-partition image; program at `0x08000000`. |
| `application.bin` | Byte-identical signed relocated image; program at `0x08010000`. |
| `descriptor.bin` | Exact 114-byte signed application descriptor used by recovery and inspection. |
| `fram.bin` | Full 32 KiB approved F-RAM programmer image. |
| `nor.bin` | Full 16 MiB W25Q128JV image. |
| `firmware_trust_store_config.h` | Exact header that must have been used for both MCU builds. |
| `manifest.json` | Deterministic artifact identity and package semantics. |
| `programming-plan.json` | Ordered safety, programming, readback, and release gates. |

Full-device external-memory images avoid ambiguity about blank/reserved areas.
The manifest records meaningful offsets so an approved programmer can later
use full-chip or sparse modes without changing the media definitions.

## Inspector

Inspection does not trust the JSON claims. It reads size-bounded artifacts,
recomputes every hash, decodes F-RAM and NOR records, compares the application
to recovery bytes, reparses the public keys, reproduces the trust header,
verifies the signature, checks vectors, and then compares all derived facts to
the manifest and programming plan.

Corruption outside meaningful ranges is detected because reserved/unallocated
bytes must retain the erased value. Artifact hashes additionally detect every
byte change.

## CMake Integration

Both application and bootloader builds validate that a supplied
`FIRMWARE_TRUST_CONFIG_DIR` is an absolute directory containing exactly the
expected header filename. CMake adds it before checked-in include paths. The
default empty header remains used when the option is absent, preserving the
current safe NUCLEO build.

## Concurrency, Resource, and Safety

- Host-only; no ISR, RTOS, target HAL, device node, CAN, or serial access.
- Input files are bounded before reads: bundle/application 458,752 bytes,
  bootloader 65,536 bytes, runtime JSON 16 KiB, PEM/header 64 KiB.
- Peak normal memory is dominated by one 16 MiB NOR image and is bounded.
- No secret is retained by this module; only public keys are accepted.
- Output publication is all-or-nothing at the directory level.

## Rejected Alternatives

- Firmware UART/CAN provisioning commands: they enlarge the attack/safety
  surface and cannot initialize blank external media before trusted boot.
- Hand-authored C key arrays: key-ID, byte-order, fingerprint, and build-target
  mismatch are too easy.
- Sparse files without explicit programmer semantics: some tools program holes
  as zero while others skip them.
- Marking factory recovery available in CONFIRMED metadata: violates the frozen
  boot-policy meaning of that flag.
- Accepting private keys and signing in the package command: mixes release-key
  authority with manufacturing assembly.
- Auto-overwriting an existing release directory: risks destroying auditable
  manufacturing evidence.
