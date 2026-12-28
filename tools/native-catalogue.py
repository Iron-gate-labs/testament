#!/usr/bin/env python3
"""Prepare and verify an offline Testament native update catalogue release."""

import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unicodedata

MAX_PAYLOAD = 64 * 1024
MAX_ARTIFACT = 128 * 1024 * 1024
FORMAT = "testament-native-updates"
# SubjectPublicKeyInfo for an RFC 8410 Ed25519 public key followed by 32 raw bytes.
ED25519_SPKI = bytes.fromhex("302a300506032b6570032100")


def bounded_read(path, maximum):
    with path.open("rb") as stream:
        data = stream.read(maximum + 1)
    if len(data) > maximum:
        raise ValueError(f"{path.name} exceeds its size limit")
    return data


def no_duplicate_keys(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Duplicate catalogue key: {key}")
        result[key] = value
    return result


def encode(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode("utf-8")


def validate(catalogue):
    if catalogue["format"] != FORMAT or catalogue["formatVersion"] != 1 or not catalogue["releases"]:
        raise ValueError("Invalid native catalogue format")
    for identifier, row in catalogue["releases"].items():
        if not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,79}", identifier):
            raise ValueError("Invalid collection identifier")
        for field, lower, upper in (("version", 2, 10**9), ("bytes", 1, MAX_ARTIFACT), ("records", 0, 250000)):
            if type(row[field]) is not int or not lower <= row[field] <= upper:
                raise ValueError(f"{identifier} has an invalid {field}")
        edition = row["edition"]
        if not edition.strip() or len(edition.encode("utf-16-le")) > 360 or any(
            unicodedata.category(character) in {"Cc", "Cf"} for character in edition
        ):
            raise ValueError(f"{identifier} has an invalid edition")
        if not re.fullmatch(r"[a-f0-9]{64}", row["sha256"]):
            raise ValueError(f"{identifier} has an invalid SHA-256 digest")


def write_new(path, content):
    # Publish the complete file atomically without overwriting an existing release.
    with tempfile.TemporaryDirectory(dir=path.parent) as directory:
        temporary = Path(directory) / "publish"
        temporary.write_bytes(content)
        temporary.chmod(0o644)
        path.hardlink_to(temporary)


def prepare(args):
    manifest = json.loads(bounded_read(args.manifest, MAX_PAYLOAD), object_pairs_hook=no_duplicate_keys)
    releases = {}
    for identifier, source in manifest.items():
        relative = Path(source["file"])
        if relative.is_absolute() or ".." in relative.parts:
            raise ValueError("Artifact paths must stay under the manifest directory")
        artifact = (args.manifest.parent / relative).resolve(strict=True)
        if not artifact.is_relative_to(args.manifest.parent.resolve()) or not artifact.is_file():
            raise ValueError("Artifact is outside the manifest directory or is not a regular file")
        content = bounded_read(artifact, MAX_ARTIFACT)
        releases[identifier] = {
            "version": source["version"], "edition": source["edition"], "records": source["records"],
            "bytes": len(content), "sha256": hashlib.sha256(content).hexdigest(),
        }
    catalogue = {"format": FORMAT, "formatVersion": 1, "releases": releases}
    validate(catalogue)
    payload = encode(catalogue)
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("Catalogue exceeds the app's supported payload size")
    write_new(args.output, payload)


def seal(args):
    payload = bounded_read(args.payload, MAX_PAYLOAD)
    catalogue = json.loads(payload, object_pairs_hook=no_duplicate_keys)
    validate(catalogue)
    if encode(catalogue) != payload:
        raise ValueError("Use the unchanged canonical payload from the prepare step")
    signature = bounded_read(args.signature, 64)
    key = bounded_read(args.public_key, 128).strip()
    if len(signature) != 64 or not re.fullmatch(rb"[0-9a-fA-F]{64}", key):
        raise ValueError("Supply a raw detached Ed25519 signature and the 64-character pinned public key")
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        for name, data in (("key.der", ED25519_SPKI + bytes.fromhex(key.decode())),
                           ("catalogue", payload), ("signature", signature)):
            (work / name).write_bytes(data)
        checked = subprocess.run(
            ["openssl", "pkeyutl", "-verify", "-pubin", "-inkey", "key.der", "-keyform", "DER",
             "-rawin", "-in", "catalogue", "-sigfile", "signature"],
            cwd=work, capture_output=True, check=False,
        )
        if checked.returncode:
            raise ValueError("Signature does not verify with the pinned public key")
    write_new(args.output, encode({"payload": base64.b64encode(payload).decode(), "signature": signature.hex()}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)
    prepare_parser = commands.add_parser("prepare")
    for name in ("manifest", "output"):
        prepare_parser.add_argument(name, type=Path)
    prepare_parser.set_defaults(run=prepare)
    seal_parser = commands.add_parser("seal")
    for name in ("payload", "signature", "public_key", "output"):
        seal_parser.add_argument(name, type=Path)
    seal_parser.set_defaults(run=seal)
    args = parser.parse_args()
    try:
        args.run(args)
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
