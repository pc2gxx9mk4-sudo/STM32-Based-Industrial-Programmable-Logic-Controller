# Industrial Controller Factory Provisioning Tool

This offline tool renders build-time public firmware trust and assembles a
deterministic manufacturing-input package. It does not sign firmware, accept a
private key, access a programmer, or prove that hardware was programmed.

## Prerequisites

- Python 3.10 or newer;
- OpenSSL with Ed25519 support;
- an already signed `.icup` bundle from `tools/can_update/can_update.py`;
- relocated application and bootloader builds made with the same generated
  trust header;
- reviewed runtime JSON matching `runtime-config.example.json`.

## Commands

Generate the public-only build header:

```bash
python3 tools/factory_provision/factory_provision.py render-trust \
  --target-id 0x00000001 \
  --key 1=/approved/release-key-1-public.pem \
  --output /approved/generated/firmware_trust_store_config.h
```

Configure both production builds with the absolute generated directory:

```bash
cmake ... -DFIRMWARE_TRUST_CONFIG_DIR=/approved/generated
```

Create a new package (existing destinations are never replaced):

```bash
python3 tools/factory_provision/factory_provision.py package \
  --target-id 0x00000001 \
  --key 1=/approved/release-key-1-public.pem \
  --trust-header /approved/generated/firmware_trust_store_config.h \
  --bundle /approved/release.icup \
  --bootloader /approved/Industrial_Controller_Bootloader.bin \
  --runtime-config tools/factory_provision/runtime-config.example.json \
  --output-dir /approved/factory-package-1
```

Run independent read-only inspection:

```bash
python3 tools/factory_provision/factory_provision.py inspect \
  --target-id 0x00000001 \
  --key 1=/approved/release-key-1-public.pem \
  /approved/factory-package-1
```

The package includes the exact application, bootloader, signed descriptor,
public trust header, full-device F-RAM/NOR images, a derived manifest, and a
programming plan. Follow the separate release/HIL gates in the plan before any
real-device programming.
