#!/usr/bin/env python3
"""Build, inspect, and transfer Industrial Controller update bundles."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import sys
import subprocess
import tempfile
from typing import Sequence

from industrial_can_update import (
    BundleError,
    ClientConfiguration,
    UpdateBundle,
    UpdateClient,
    UpdateError,
    build_descriptor_prefix,
    canonical_message_from_prefix,
)
from industrial_can_update.client import ProgressEvent
from industrial_can_update.protocol import DESCRIPTOR_LENGTH, MAX_IMAGE_LENGTH


def _bounded_read(path: Path, maximum: int, label: str) -> bytes:
    size = path.stat().st_size
    if size > maximum:
        raise BundleError(f"{label} exceeds {maximum} bytes")
    return path.read_bytes()


def _load_bundle(path: Path) -> UpdateBundle:
    maximum = 16 + DESCRIPTOR_LENGTH + MAX_IMAGE_LENGTH
    return UpdateBundle.from_bytes(_bounded_read(path, maximum, "bundle"))


def _atomic_write(path: Path, content: bytes, *, force: bool) -> None:
    if path.exists() and not force:
        raise FileExistsError(f"output already exists: {path}")
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb",
            prefix=f".{path.name}.",
            suffix=".tmp",
            dir=path.parent,
            delete=False,
        ) as temporary:
            temporary_name = temporary.name
            temporary.write(content)
            temporary.flush()
            os.fsync(temporary.fileno())
        if force:
            os.replace(temporary_name, path)
        else:
            try:
                os.link(temporary_name, path)
            except FileExistsError as error:
                raise FileExistsError(f"output already exists: {path}") from error
            os.unlink(temporary_name)
        temporary_name = None
    finally:
        if temporary_name is not None:
            try:
                os.unlink(temporary_name)
            except FileNotFoundError:
                pass


def _bundle_command(arguments: argparse.Namespace) -> int:
    descriptor = _bounded_read(
        arguments.descriptor,
        DESCRIPTOR_LENGTH,
        "descriptor",
    )
    image = _bounded_read(arguments.image, MAX_IMAGE_LENGTH, "image")
    bundle = UpdateBundle.create(descriptor, image)
    _atomic_write(arguments.output, bundle.to_bytes(), force=arguments.force)
    print(
        f"Created {arguments.output} ({len(bundle.image)} image bytes); "
        "signature was not verified."
    )
    return 0


def _run_openssl(
    executable: str,
    arguments: list[str],
) -> subprocess.CompletedProcess[bytes]:
    try:
        completed = subprocess.run(
            [executable, *arguments],
            check=False,
            capture_output=True,
        )
    except FileNotFoundError as error:
        raise RuntimeError(f"OpenSSL executable was not found: {executable}") from error
    if completed.returncode != 0:
        detail = completed.stderr.decode("utf-8", errors="replace").strip()
        if not detail:
            detail = f"exit status {completed.returncode}"
        raise RuntimeError(f"OpenSSL command failed: {detail}")
    return completed


def _sign_descriptor_command(arguments: argparse.Namespace) -> int:
    if arguments.output.exists() and not arguments.force:
        raise FileExistsError(f"output already exists: {arguments.output}")
    image = _bounded_read(arguments.image, MAX_IMAGE_LENGTH, "image")
    prefix = build_descriptor_prefix(
        image,
        firmware_version=arguments.firmware_version,
        target_id=arguments.target_id,
        key_id=arguments.key_id,
    )
    message = canonical_message_from_prefix(prefix)

    passphrase_arguments: list[str] = []
    if arguments.passphrase_env is not None:
        environment_name = arguments.passphrase_env
        if not environment_name.isidentifier():
            raise ValueError("passphrase environment-variable name is invalid")
        if environment_name not in os.environ:
            raise ValueError(
                f"passphrase environment variable is not set: {environment_name}"
            )
        passphrase_arguments = ["-passin", f"env:{environment_name}"]

    with tempfile.TemporaryDirectory(prefix="industrial-update-sign-") as directory:
        temporary_directory = Path(directory)
        message_path = temporary_directory / "message.bin"
        signature_path = temporary_directory / "signature.bin"
        public_pem_path = temporary_directory / "public.pem"
        public_der_path = temporary_directory / "public.der"
        message_path.write_bytes(message)

        _run_openssl(
            arguments.openssl,
            [
                "pkey",
                "-in",
                str(arguments.private_key),
                "-pubout",
                "-out",
                str(public_pem_path),
                *passphrase_arguments,
            ],
        )
        _run_openssl(
            arguments.openssl,
            [
                "pkey",
                "-pubin",
                "-in",
                str(public_pem_path),
                "-outform",
                "DER",
                "-out",
                str(public_der_path),
            ],
        )
        public_der = public_der_path.read_bytes()
        ed25519_der_prefix = bytes.fromhex("302a300506032b6570032100")
        if len(public_der) != 44 or not public_der.startswith(ed25519_der_prefix):
            raise ValueError("private key is not an Ed25519 key")
        public_key = public_der[-32:]

        _run_openssl(
            arguments.openssl,
            [
                "pkeyutl",
                "-sign",
                "-rawin",
                "-inkey",
                str(arguments.private_key),
                "-in",
                str(message_path),
                "-out",
                str(signature_path),
                *passphrase_arguments,
            ],
        )
        signature = signature_path.read_bytes()
        if len(signature) != 64:
            raise RuntimeError("OpenSSL returned a non-64-byte Ed25519 signature")
        _run_openssl(
            arguments.openssl,
            [
                "pkeyutl",
                "-verify",
                "-pubin",
                "-inkey",
                str(public_pem_path),
                "-rawin",
                "-in",
                str(message_path),
                "-sigfile",
                str(signature_path),
            ],
        )

    descriptor = prefix + signature
    UpdateBundle.create(descriptor, image)
    _atomic_write(arguments.output, descriptor, force=arguments.force)
    fingerprint = hashlib.sha256(public_key).hexdigest()
    print(
        f"Created {arguments.output} with Ed25519 key ID {arguments.key_id}; "
        f"public-key SHA-256={fingerprint}."
    )
    return 0


def _inspect_command(arguments: argparse.Namespace) -> int:
    bundle = _load_bundle(arguments.bundle)
    values = bundle.as_dict()
    if arguments.json:
        print(json.dumps(values, indent=2, sort_keys=True))
    else:
        for key, value in values.items():
            print(f"{key}: {value}")
    return 0


class _ProgressPrinter:
    def __init__(self) -> None:
        self._last_phase = ""
        self._last_bytes = -4096

    def __call__(self, event: ProgressEvent) -> None:
        changed_phase = event.phase != self._last_phase
        enough_progress = event.accepted_bytes - self._last_bytes >= 4096
        complete = event.total_bytes > 0 and event.accepted_bytes == event.total_bytes
        if not (changed_phase or enough_progress or complete):
            return
        self._last_phase = event.phase
        self._last_bytes = event.accepted_bytes
        state = "" if event.target_state is None else f" state={event.target_state.name}"
        progress = ""
        if event.total_bytes > 0:
            progress = f" {event.accepted_bytes}/{event.total_bytes}"
        print(f"{event.phase}:{progress}{state} retries={event.retries}")


def _parse_integer(value: str) -> int:
    try:
        return int(value, 0)
    except ValueError as error:
        raise argparse.ArgumentTypeError(
            f"invalid integer value: {value}"
        ) from error


def _transfer_command(arguments: argparse.Namespace) -> int:
    configuration = ClientConfiguration(
        node_id=arguments.node_id,
        client_id=arguments.client_id,
        response_timeout=arguments.response_timeout,
        max_retries=arguments.retries,
        poll_interval=arguments.poll_interval,
        overall_deadline=arguments.deadline,
        keepalive_interval=arguments.keepalive_interval,
    )
    bundle = _load_bundle(arguments.bundle)
    if not arguments.maintenance_authorized:
        raise ValueError(
            "transfer requires --maintenance-authorized after physical target setup"
        )

    from industrial_can_update.python_can_adapter import PythonCanAdapter

    adapter = PythonCanAdapter(
        interface=arguments.interface,
        channel=arguments.channel,
        bitrate=arguments.bitrate,
        node_id=arguments.node_id,
    )
    try:
        client = UpdateClient(adapter, configuration, _ProgressPrinter())
        report = client.transfer(bundle, arguments.slot)
    finally:
        adapter.shutdown()

    print(
        "Target reported structurally committed staged image: "
        f"bytes={report.accepted_bytes} blocks={report.image_blocks} "
        f"retries={report.retries} elapsed={report.elapsed_seconds:.3f}s. "
        "Signature, boot selection, boot, and confirmation were not verified."
    )
    return 0


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Industrial Controller CAN application-staging host tool"
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    sign_descriptor = subparsers.add_parser(
        "sign-descriptor",
        help="create a signed descriptor using an external OpenSSL private key",
    )
    sign_descriptor.add_argument("--image", type=Path, required=True)
    sign_descriptor.add_argument("--private-key", type=Path, required=True)
    sign_descriptor.add_argument("--firmware-version", type=_parse_integer, required=True)
    sign_descriptor.add_argument("--target-id", type=_parse_integer, required=True)
    sign_descriptor.add_argument("--key-id", type=_parse_integer, required=True)
    sign_descriptor.add_argument("--output", type=Path, required=True)
    sign_descriptor.add_argument("--passphrase-env")
    sign_descriptor.add_argument("--openssl", default="openssl")
    sign_descriptor.add_argument("--force", action="store_true")
    sign_descriptor.set_defaults(function=_sign_descriptor_command)

    bundle = subparsers.add_parser(
        "bundle", help="assemble a validated descriptor and image"
    )
    bundle.add_argument("--descriptor", type=Path, required=True)
    bundle.add_argument("--image", type=Path, required=True)
    bundle.add_argument("--output", type=Path, required=True)
    bundle.add_argument("--force", action="store_true")
    bundle.set_defaults(function=_bundle_command)

    inspect = subparsers.add_parser("inspect", help="validate and inspect a bundle")
    inspect.add_argument("bundle", type=Path)
    inspect.add_argument("--json", action="store_true")
    inspect.set_defaults(function=_inspect_command)

    transfer = subparsers.add_parser(
        "transfer", help="stage a validated bundle over an external CAN adapter"
    )
    transfer.add_argument("bundle", type=Path)
    transfer.add_argument("--interface", required=True)
    transfer.add_argument("--channel", required=True)
    transfer.add_argument("--bitrate", type=int, required=True)
    transfer.add_argument("--node-id", type=int, required=True)
    transfer.add_argument("--client-id", type=int, default=1)
    transfer.add_argument("--slot", type=int, choices=(0, 1), required=True)
    transfer.add_argument("--maintenance-authorized", action="store_true")
    transfer.add_argument("--response-timeout", type=float, default=0.250)
    transfer.add_argument("--retries", type=int, default=3)
    transfer.add_argument("--poll-interval", type=float, default=0.050)
    transfer.add_argument("--deadline", type=float, default=1800.0)
    transfer.add_argument("--keepalive-interval", type=float, default=2.0)
    transfer.set_defaults(function=_transfer_command)
    return parser


def main(arguments: Sequence[str] | None = None) -> int:
    parser = _parser()
    parsed = parser.parse_args(arguments)
    try:
        return int(parsed.function(parsed))
    except KeyboardInterrupt:
        print("Interrupted; active session abort was attempted.", file=sys.stderr)
        return 130
    except (BundleError, FileExistsError, OSError, UpdateError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    except RuntimeError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 3


if __name__ == "__main__":
    raise SystemExit(main())
