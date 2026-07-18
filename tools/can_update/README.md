# CAN Update Host Tool

This Python 3.10+ tool signs descriptors, assembles, inspects, and transfers
Industrial Controller application-staging bundles. Bundle and fake-target
tests use only the Python standard library. Descriptor signing additionally
requires OpenSSL 3.x. Real CAN transfer additionally requires `python-can` 4.x
and a supported external CAN interface.

The tool never generates or stores a private key. It uses an externally managed
Ed25519 PEM key only for the explicit `sign-descriptor` command. It does not
select firmware for boot, reset a controller, or claim that staged firmware is
authentic.

## Run Tests

```bash
PYTHONPATH=tools/can_update \
python3 -m unittest discover \
  -s tools/can_update/tests \
  -t tools/can_update \
  -v
```

The same suite is registered as `can_update_client_host_test` in the firmware
host CTest build.

## Sign a Descriptor

Generate and protect the release key outside the repository. This development
example uses an encrypted Ed25519 PEM and reads its passphrase from an
environment variable so the passphrase is not placed in the command line:

```bash
umask 077
openssl genpkey -algorithm ED25519 \
  -aes-256-cbc \
  -pass env:UPDATE_KEY_PASSPHRASE \
  -out signing-key.pem

python3 tools/can_update/can_update.py sign-descriptor \
  --image Industrial_Controller.bin \
  --private-key signing-key.pem \
  --passphrase-env UPDATE_KEY_PASSPHRASE \
  --firmware-version 1 \
  --target-id 0x0001 \
  --key-id 1 \
  --output candidate.desc
```

Do not put `signing-key.pem`, its passphrase, or temporary copies in source
control. Production signing requires access control, backups, rotation, audit,
and an independently reviewed public-key provisioning process. The checked-in
target trust store intentionally contains no public key and therefore rejects
all candidates.

## Assemble and Inspect

```bash
python3 tools/can_update/can_update.py bundle \
  --descriptor candidate.desc \
  --image Industrial_Controller.bin \
  --output candidate.icup

python3 tools/can_update/can_update.py inspect candidate.icup --json
```

## Real Transfer

Install the optional adapter library in a dedicated virtual environment:

```bash
python3 -m pip install 'python-can>=4,<5'
```

A representative SocketCAN command is shown below. Do not run it until an
external CAN interface, transceiver, terminated bus, fitted NOR, and physical
maintenance authorization are present.

```bash
python3 tools/can_update/can_update.py transfer candidate.icup \
  --interface socketcan \
  --channel can0 \
  --bitrate 500000 \
  --node-id 1 \
  --client-id 1 \
  --slot 0 \
  --maintenance-authorized
```

Successful completion means only that the application reported a structurally
committed staged candidate. Signature verification, boot selection, boot, and
confirmation are separate target policies.
