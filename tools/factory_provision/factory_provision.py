#!/usr/bin/env python3
"""Create and inspect deterministic Industrial Controller factory packages."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import sys
import tempfile
from typing import Sequence

from industrial_factory import (
    FactoryFormatError,
    TrustError,
    create_package,
    inspect_package,
    load_public_keys,
    render_trust_header,
)


def _parse_integer(value: str) -> int:
    try:
        return int(value, 0)
    except ValueError as error:
        raise argparse.ArgumentTypeError(
            f"invalid integer value: {value}"
        ) from error


def _atomic_write(path: Path, content: bytes, force: bool) -> None:
    if path.exists() and not force:
        raise FileExistsError(f"output already exists: {path}")
    if path.is_symlink():
        raise FactoryFormatError("output path must not be a symbolic link")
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


def _render_trust(arguments: argparse.Namespace) -> int:
    keys = load_public_keys(arguments.key, arguments.openssl)
    header = render_trust_header(keys, arguments.target_id)
    _atomic_write(arguments.output, header, arguments.force)
    fingerprints = ", ".join(
        f"ID {key.key_id} SHA-256={key.fingerprint}" for key in keys
    )
    print(
        f"Created {arguments.output} for target 0x{arguments.target_id:08X}; "
        f"{fingerprints}."
    )
    return 0


def _package(arguments: argparse.Namespace) -> int:
    keys = load_public_keys(arguments.key, arguments.openssl)
    manifest = create_package(
        bundle_path=arguments.bundle,
        bootloader_path=arguments.bootloader,
        runtime_path=arguments.runtime_config,
        trust_header_path=arguments.trust_header,
        destination=arguments.output_dir,
        keys=keys,
        target_id=arguments.target_id,
        openssl=arguments.openssl,
    )
    print(
        f"Created and self-inspected {arguments.output_dir}; "
        f"target={manifest['product_target_id']} "
        f"release={manifest['release_counter']}. "
        "The package has not been programmed to hardware."
    )
    return 0


def _inspect(arguments: argparse.Namespace) -> int:
    keys = load_public_keys(arguments.key, arguments.openssl)
    manifest = inspect_package(
        arguments.package_directory,
        keys=keys,
        target_id=arguments.target_id,
        openssl=arguments.openssl,
    )
    print(
        f"PASS: {arguments.package_directory} is internally consistent; "
        f"target={manifest['product_target_id']} "
        f"release={manifest['release_counter']}. "
        "This read-only result is not hardware-programming evidence."
    )
    return 0


def _add_trust_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--target-id", type=_parse_integer, required=True)
    parser.add_argument(
        "--key",
        action="append",
        required=True,
        metavar="ID=PUBLIC.PEM",
        help="trusted Ed25519 public key; repeat for up to four keys",
    )
    parser.add_argument("--openssl", default="openssl")


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Industrial Controller offline factory-package tool"
    )
    commands = parser.add_subparsers(dest="command", required=True)

    render = commands.add_parser(
        "render-trust",
        help="render deterministic public firmware-trust configuration",
    )
    _add_trust_arguments(render)
    render.add_argument("--output", type=Path, required=True)
    render.add_argument("--force", action="store_true")
    render.set_defaults(function=_render_trust)

    package = commands.add_parser(
        "package",
        help="create and self-inspect a new factory package directory",
    )
    _add_trust_arguments(package)
    package.add_argument("--bundle", type=Path, required=True)
    package.add_argument("--bootloader", type=Path, required=True)
    package.add_argument("--runtime-config", type=Path, required=True)
    package.add_argument("--trust-header", type=Path, required=True)
    package.add_argument("--output-dir", type=Path, required=True)
    package.set_defaults(function=_package)

    inspect = commands.add_parser(
        "inspect",
        help="read-only validation of every factory package artifact",
    )
    _add_trust_arguments(inspect)
    inspect.add_argument("package_directory", type=Path)
    inspect.set_defaults(function=_inspect)
    return parser


def main(arguments: Sequence[str] | None = None) -> int:
    parser = _parser()
    parsed = parser.parse_args(arguments)
    try:
        return int(parsed.function(parsed))
    except KeyboardInterrupt:
        print("Interrupted; no hardware operation was active.", file=sys.stderr)
        return 130
    except (
        FactoryFormatError,
        FileExistsError,
        OSError,
        TrustError,
        ValueError,
    ) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
