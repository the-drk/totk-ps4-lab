#!/usr/bin/env python3
"""Verify private link inputs against a caller-supplied hash manifest.

The manifest lists relative paths, sizes and SHA-256 hashes only. This tool
never prints file contents, copies inputs into the repository or runs a link.
Use it locally with authorized private inputs before the 1.4.3 link step.
"""
import argparse
import hashlib
from pathlib import Path, PurePosixPath

EXPECTED_VERSION = "v143"


def safe_relative(value):
    if not isinstance(value, str) or not value or "\\" in value or "\0" in value:
        raise ValueError("Invalid relative path")
    path = PurePosixPath(value)
    if path.is_absolute():
        raise ValueError(f"Path must be relative: {value}")
    if any(part in ("", ".", "..") for part in value.split("/")):
        raise ValueError(f"Unsafe relative path: {value}")
    return path


def file_digest(path):
    digest = hashlib.sha256()
    size = 0
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
            size += len(chunk)
    return size, digest.hexdigest()


def check_no_symlink(root, relative):
    current = root
    for part in PurePosixPath(relative).parts:
        current = current / part
        if current.is_symlink():
            raise ValueError(f"Symlink input is not allowed: {relative}")


def regular_files(root, manifest_path=None):
    root = Path(root)
    if root.is_symlink() or not root.is_dir():
        raise ValueError("Private input root must be a directory")
    for path in sorted(root.rglob("*")):
        relative = path.relative_to(root).as_posix()
        if path.is_symlink():
            raise ValueError(f"Symlink in private input root: {relative}")
        if path.is_dir():
            continue
        if manifest_path is not None and path.resolve() == manifest_path.resolve():
            continue
        if not path.is_file():
            raise ValueError(f"Unsupported private input entry: {relative}")
        yield relative, path


def collect_files(root, manifest_path=None):
    inputs = []
    for relative, path in regular_files(root, manifest_path):
        size, digest = file_digest(path)
        inputs.append({"path": relative, "bytes": size, "sha256": digest})
    return inputs


def manifest_digest(inputs):
    digest = hashlib.sha256()
    for item in sorted(inputs, key=lambda entry: entry["path"]):
        digest.update(item["path"].encode("utf-8"))
        digest.update(b"\0")
        digest.update(str(item["bytes"]).encode("ascii"))
        digest.update(b"\0")
        digest.update(item["sha256"].encode("ascii"))
        digest.update(b"\n")
    return digest.hexdigest()


def capture_manifest(root, version=EXPECTED_VERSION, strict=True):
    if version != EXPECTED_VERSION:
        raise ValueError(f"Private link manifest must target {EXPECTED_VERSION}")
    inputs = collect_files(root)
    if not inputs:
        raise ValueError("Private input root contains no regular files")
    return {"schema": 1, "version": version, "strict": bool(strict), "inputs": inputs}


def verify_manifest(manifest, root, expect_version=EXPECTED_VERSION):
    if not isinstance(manifest, dict) or manifest.get("schema") != 1:
        raise ValueError("Unsupported private manifest schema")
    if manifest.get("version") != expect_version:
        raise ValueError(f"Private manifest version must be {expect_version}")
    strict = manifest.get("strict")
    if not isinstance(strict, bool):
        raise ValueError("strict must be a boolean")
    root = Path(root)
    if root.is_symlink() or not root.is_dir():
        raise ValueError("Private input root must be a directory")
    root = root.resolve()
    inputs = manifest.get("inputs")
    if not isinstance(inputs, list) or not inputs:
        raise ValueError("Private manifest inputs must be a nonempty list")
    seen = set()
    total = 0
    normalized = []
    for item in inputs:
        if not isinstance(item, dict):
            raise ValueError("Invalid private input entry")
        relative = item.get("path")
        path = safe_relative(relative)
        key = path.as_posix()
        if key in seen:
            raise ValueError(f"Duplicate private input path: {relative}")
        seen.add(key)
        size = item.get("bytes")
        digest = item.get("sha256")
        if type(size) is not int or size < 0:
            raise ValueError(f"Invalid size for private input: {relative}")
        if (not isinstance(digest, str) or len(digest) != 64
                or any(c not in "0123456789abcdef" for c in digest)):
            raise ValueError(f"Invalid hash for private input: {relative}")
        check_no_symlink(root, key)
        target = root / key
        resolved = target.resolve()
        if root not in resolved.parents:
            raise ValueError(f"Private input escapes root: {relative}")
        if not target.is_file():
            raise ValueError(f"Missing private input: {relative}")
        actual_size, actual_digest = file_digest(target)
        if actual_size != size or actual_digest != digest:
            raise ValueError(f"Private input changed: {relative}")
        total += actual_size
        normalized.append({"path": key, "bytes": size, "sha256": digest})
    if strict:
        present = {relative for relative, _ in regular_files(root)}
        expected = set(seen)
        extra = sorted(present - expected)
        if extra:
            raise ValueError("Unexpected private input: " + extra[0])
        missing = sorted(expected - present)
        if missing:
            raise ValueError("Missing private input: " + missing[0])
    return {
        "version": expect_version,
        "files": len(normalized),
        "bytes": total,
        "digest": manifest_digest(normalized),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("capture", "verify"))
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--version", default=EXPECTED_VERSION)
    parser.add_argument("--non-strict", action="store_true")
    args = parser.parse_args()
    try:
        if args.mode == "capture":
            if args.manifest.exists():
                raise ValueError("Refusing to overwrite an existing private manifest")
            manifest = capture_manifest(args.root, args.version, not args.non_strict)
            args.manifest.parent.mkdir(parents=True, exist_ok=True)
            import json
            args.manifest.write_text(json.dumps(manifest, indent=2) + "\n",
                encoding="utf-8")
            total = sum(item["bytes"] for item in manifest["inputs"])
            print(f"PASS private input captured version={args.version} "
                f"files={len(manifest['inputs'])} bytes={total}")
        else:
            import json
            manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
            summary = verify_manifest(manifest, args.root, args.version)
            print(f"PASS private input gate version={summary['version']} "
                f"files={summary['files']} bytes={summary['bytes']} "
                f"digest={summary['digest'][:12]}")
    except ValueError as error:
        raise SystemExit(f"FAIL private input gate: {error}")


if __name__ == "__main__":
    main()
