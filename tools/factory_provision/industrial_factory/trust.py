"""Ed25519 public trust parsing, verification, and C header rendering."""

from __future__ import annotations

from dataclasses import dataclass
import hashlib
from pathlib import Path
import subprocess
import tempfile

ED25519_DER_PREFIX = bytes.fromhex("302a300506032b6570032100")
MAX_PUBLIC_KEY_FILE = 65_536


class TrustError(ValueError):
    """Raised when public release trust is invalid or mismatched."""


@dataclass(frozen=True, slots=True)
class PublicKey:
    """Validated immutable public trust entry."""

    key_id: int
    raw: bytes
    fingerprint: str


def _run_openssl(openssl: str, arguments: list[str]) -> bytes:
    try:
        result = subprocess.run(
            [openssl, *arguments],
            check=False,
            capture_output=True,
        )
    except FileNotFoundError as error:
        raise TrustError(f"OpenSSL executable was not found: {openssl}") from error
    if result.returncode != 0:
        detail = result.stderr.decode("utf-8", errors="replace").strip()
        raise TrustError(
            f"OpenSSL public-key operation failed: {detail or result.returncode}"
        )
    return result.stdout


def load_public_keys(
    specifications: list[str],
    openssl: str = "openssl",
) -> list[PublicKey]:
    """Load sorted unique ID=public.pem Ed25519 entries."""

    if not 1 <= len(specifications) <= 4:
        raise TrustError("one through four public keys are required")
    keys: list[PublicKey] = []
    seen: set[int] = set()
    for specification in specifications:
        identifier, separator, filename = specification.partition("=")
        if not separator or not filename:
            raise TrustError("key specification must use ID=public.pem")
        try:
            key_id = int(identifier, 0)
        except ValueError as error:
            raise TrustError(f"public key ID is invalid: {identifier}") from error
        if not 1 <= key_id <= 0xFE or key_id in seen:
            raise TrustError(
                "public key IDs must be unique values from 1 through 254"
            )
        path = Path(filename)
        try:
            size = path.stat().st_size
        except OSError as error:
            raise TrustError(f"public key cannot be read: {path}") from error
        if (
            not path.is_file()
            or path.is_symlink()
            or not 1 <= size <= MAX_PUBLIC_KEY_FILE
        ):
            raise TrustError(f"public key file is invalid: {path}")
        try:
            encoded_key = path.read_bytes()
        except OSError as error:
            raise TrustError(f"public key cannot be read: {path}") from error
        if len(encoded_key) != size or not 1 <= len(encoded_key) <= MAX_PUBLIC_KEY_FILE:
            raise TrustError(f"public key changed while being read: {path}")
        if b"PRIVATE KEY" in encoded_key:
            raise TrustError(f"private key input is forbidden: ID {key_id}")
        der = _run_openssl(
            openssl,
            ["pkey", "-pubin", "-in", str(path), "-outform", "DER"],
        )
        if len(der) != 44 or not der.startswith(ED25519_DER_PREFIX):
            raise TrustError(f"public key is not Ed25519: ID {key_id}")
        raw = der[-32:]
        if raw in (bytes(32), bytes([0xFF]) * 32):
            raise TrustError(f"public key bytes are invalid: ID {key_id}")
        keys.append(PublicKey(key_id, raw, hashlib.sha256(raw).hexdigest()))
        seen.add(key_id)
    return sorted(keys, key=lambda key: key.key_id)


def render_trust_header(keys: list[PublicKey], target_id: int) -> bytes:
    """Render deterministic build-time trust configuration."""

    if not 1 <= target_id <= 0xFFFF_FFFF or not 1 <= len(keys) <= 4:
        raise TrustError("trust target/key count is invalid")
    if len({key.key_id for key in keys}) != len(keys):
        raise TrustError("trust key IDs are not unique")
    for key in keys:
        if (
            not 1 <= key.key_id <= 0xFE
            or len(key.raw) != 32
            or key.raw in (bytes(32), bytes([0xFF]) * 32)
            or key.fingerprint != hashlib.sha256(key.raw).hexdigest()
        ):
            raise TrustError("trust key entry is invalid")
    ordered = sorted(keys, key=lambda key: key.key_id)
    lines = [
        "/**",
        " * @file firmware_trust_store_config.h",
        " * @brief Generated public release trust configuration.",
        " *",
        " * This file contains public keys only. Regenerate through the reviewed",
        " * factory-provisioning tool; do not hand-edit key bytes.",
        " */",
        "",
        "#ifndef FIRMWARE_TRUST_STORE_CONFIG_H",
        "#define FIRMWARE_TRUST_STORE_CONFIG_H",
        "",
        f"#define FIRMWARE_TRUST_CONFIG_TARGET_ID 0x{target_id:08X}UL",
        f"#define FIRMWARE_TRUST_CONFIG_KEY_COUNT {len(ordered)}U",
        "",
    ]
    for key in ordered:
        lines.append(
            f"/* Key ID {key.key_id}; raw-public-key SHA-256 "
            f"{key.fingerprint}. */"
        )
    initializers: list[str] = []
    for key in ordered:
        public_bytes = ", ".join(f"0x{byte:02X}U" for byte in key.raw)
        initializers.append(
            "{ .algorithm = SIGNED_IMAGE_ALGORITHM_ED25519, "
            f".key_id = {key.key_id}U, .public_key = {{ {public_bytes} }} }}"
        )
    lines.extend(
        (
            "",
            "#define FIRMWARE_TRUST_CONFIG_KEY_INITIALIZERS "
            "{ " + ", ".join(initializers) + " }",
            "",
            "#endif /* FIRMWARE_TRUST_STORE_CONFIG_H */",
            "",
        )
    )
    return "\n".join(lines).encode("ascii")


def verify_ed25519(
    key: PublicKey,
    message: bytes,
    signature: bytes,
    openssl: str = "openssl",
) -> None:
    """Verify one raw Ed25519 signature with the selected public key."""

    if len(message) != 66 or len(signature) != 64:
        raise TrustError("signed message or Ed25519 signature length is invalid")
    with tempfile.TemporaryDirectory(
        prefix="industrial-factory-verify-"
    ) as directory:
        root = Path(directory)
        key_path = root / "public.der"
        message_path = root / "message.bin"
        signature_path = root / "signature.bin"
        key_path.write_bytes(ED25519_DER_PREFIX + key.raw)
        message_path.write_bytes(message)
        signature_path.write_bytes(signature)
        _run_openssl(
            openssl,
            [
                "pkeyutl",
                "-verify",
                "-pubin",
                "-keyform",
                "DER",
                "-inkey",
                str(key_path),
                "-rawin",
                "-in",
                str(message_path),
                "-sigfile",
                str(signature_path),
            ],
        )
