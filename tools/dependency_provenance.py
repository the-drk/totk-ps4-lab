#!/usr/bin/env python3
"""Verify a pinned dependency-provenance record for a selected runtime link.

The record binds selected adapter sources and symbols to the source lock.
It never reads game data, SDK files or private configuration and prints no
file contents; it checks hashes, provider uniqueness and baseline coverage.
"""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath

REQUIRED_SOURCE = "pc-recomp"
EXPECTED_VERSION = "v143"


def validate_lock(path):
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    if data.get("schema") != 1:
        raise ValueError("Unsupported source lock schema")
    commits = {}
    for name, source in data.get("sources", {}).items():
        commit = source.get("commit", "")
        if len(commit) != 40 or any(c not in "0123456789abcdef" for c in commit):
            raise ValueError(f"Invalid locked commit for source: {name}")
        if not source.get("url", "").startswith("https://github.com/"):
            raise ValueError(f"Unsupported source URL for source: {name}")
        commits[name] = commit
    return commits


def safe_relative(value):
    if not isinstance(value, str) or not value or "\\" in value or "\0" in value:
        raise ValueError("Invalid relative path")
    path = PurePosixPath(value)
    if path.is_absolute():
        raise ValueError(f"Path must be relative: {value}")
    if any(part in ("", ".", "..") for part in path.parts):
        raise ValueError(f"Unsafe relative path: {value}")
    return path


def load_source(root, relative, expected_bytes=None, expected_sha=None):
    path = root / safe_relative(relative)
    if path.is_symlink():
        raise ValueError(f"Adapter source must not be a symlink: {relative}")
    if not path.is_file():
        raise ValueError(f"Missing adapter source: {relative}")
    data = path.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if expected_bytes is not None and len(data) != expected_bytes:
        raise ValueError(f"Adapter source size changed: {relative}")
    if expected_sha is not None and digest != expected_sha:
        raise ValueError(f"Adapter source hash changed: {relative}")
    return {"path": relative, "bytes": len(data), "sha256": digest}


def unique_strings(values, label):
    if not isinstance(values, list) or any(not isinstance(v, str) or not v for v in values):
        raise ValueError(f"{label} must be a list of nonempty strings")
    if len(set(values)) != len(values):
        raise ValueError(f"{label} contains duplicate entries")
    return set(values)


def canonical_digest(record):
    core = {key: value for key, value in record.items() if key != "digest"}
    raw = json.dumps(core, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(raw).hexdigest()


def verify_record(record, root, lock_path, require_digest=True):
    if not isinstance(record, dict) or record.get("schema") != 1:
        raise ValueError("Unsupported provenance record schema")
    if record.get("version") != EXPECTED_VERSION:
        raise ValueError("Provenance record must target version v143")
    root = Path(root).resolve()
    if not root.is_dir():
        raise ValueError("Provenance root is not a directory")
    commits = validate_lock(lock_path)
    sources = record.get("source_lock")
    if not isinstance(sources, dict) or not sources:
        raise ValueError("source_lock must be a nonempty mapping")
    if REQUIRED_SOURCE not in sources:
        raise ValueError("source_lock must include pc-recomp")
    for name, commit in sources.items():
        if name not in commits:
            raise ValueError(f"Unknown locked source: {name}")
        if commit != commits[name]:
            raise ValueError(f"Source lock mismatch for {name}")

    adapter_inputs = record.get("adapter_sources")
    if not isinstance(adapter_inputs, list) or not adapter_inputs:
        raise ValueError("adapter_sources must be a nonempty list")
    seen_paths = set()
    source_summaries = []
    for item in adapter_inputs:
        if not isinstance(item, dict):
            raise ValueError("Invalid adapter source entry")
        relative = item.get("path")
        path = safe_relative(relative)
        if path.as_posix() in seen_paths:
            raise ValueError(f"Duplicate adapter source: {relative}")
        seen_paths.add(path.as_posix())
        size = item.get("bytes")
        digest = item.get("sha256")
        if not isinstance(size, int) or size < 0:
            raise ValueError(f"Invalid adapter source size: {relative}")
        if (not isinstance(digest, str) or len(digest) != 64
                or any(c not in "0123456789abcdef" for c in digest)):
            raise ValueError(f"Invalid adapter source hash: {relative}")
        source_summaries.append(load_source(root, relative, size, digest))

    coverage = record.get("coverage")
    if not isinstance(coverage, dict):
        raise ValueError("coverage must be an object")
    declarations = unique_strings(coverage.get("external_declarations"),
        "external_declarations")
    definitions = unique_strings(coverage.get("adapter_definitions"),
        "adapter_definitions")
    duplicates = unique_strings(coverage.get("duplicate_adapter_definitions"),
        "duplicate_adapter_definitions")
    unexpected = unique_strings(coverage.get("unexpected_adapter_definitions"),
        "unexpected_adapter_definitions")
    if duplicates:
        raise ValueError("Duplicate adapter providers: " + ", ".join(sorted(duplicates)))
    if unexpected:
        raise ValueError("Unexpected adapter definitions: " + ", ".join(sorted(unexpected)))
    extra_definitions = definitions - declarations
    if extra_definitions:
        raise ValueError("Adapter defines undeclared symbols: "
            + ", ".join(sorted(extra_definitions)))

    baseline = unique_strings(record.get("baseline"), "baseline")
    if not baseline:
        raise ValueError("baseline must not be empty")
    if baseline - declarations:
        raise ValueError("Baseline absent from external declarations: "
            + ", ".join(sorted(baseline - declarations)))
    if baseline - definitions:
        raise ValueError("Adapter API regression: " + ", ".join(sorted(baseline - definitions)))

    units = record.get("selected_units")
    if not isinstance(units, list) or not units:
        raise ValueError("selected_units must be a nonempty list")
    seen_units = set()
    for unit in units:
        if not isinstance(unit, dict):
            raise ValueError("Invalid selected unit entry")
        name = unit.get("name")
        if not isinstance(name, str) or not name or name in seen_units:
            raise ValueError("Selected unit names must be nonempty and unique")
        seen_units.add(name)
        satisfied = unique_strings(unit.get("adapter_satisfied"),
            f"adapter_satisfied for {name}")
        missing = unique_strings(unit.get("missing_platform"),
            f"missing_platform for {name}")
        unique_strings(unit.get("other_unresolved"), f"other_unresolved for {name}")
        if missing:
            raise ValueError("Unresolved platform imports for "
                f"{name}: " + ", ".join(sorted(missing)))
        if satisfied - definitions:
            raise ValueError("Satisfied symbols without an adapter provider for "
                f"{name}: " + ", ".join(sorted(satisfied - definitions)))
        if satisfied - declarations:
            raise ValueError("Satisfied symbols absent from declarations for "
                f"{name}: " + ", ".join(sorted(satisfied - declarations)))

    excluded = unique_strings(record.get("desktop_excluded"), "desktop_excluded")
    overlap = excluded & definitions
    if overlap:
        raise ValueError("Excluded desktop providers present: " + ", ".join(sorted(overlap)))

    digest = canonical_digest(record)
    if require_digest:
        if record.get("digest") != digest:
            raise ValueError("Provenance digest mismatch or missing digest")
    elif "digest" in record:
        raise ValueError("Capture input must not already contain a digest")
    return {
        "version": EXPECTED_VERSION,
        "digest": digest,
        "adapter_sources": len(source_summaries),
        "definitions": len(definitions & declarations),
        "selected_units": len(units),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("capture", "verify"))
    parser.add_argument("--record", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--lock", type=Path, default=Path("sources.lock.json"))
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        record = json.loads(args.record.read_text(encoding="utf-8"))
        if args.mode == "capture":
            summary = verify_record(record, args.root, args.lock, require_digest=False)
            record = {key: value for key, value in record.items() if key != "digest"}
            record["digest"] = summary["digest"]
            output = args.output or args.record
            output.write_text(json.dumps(record, indent=2, sort_keys=True) + "\n",
                encoding="utf-8")
            print("PASS dependency provenance captured digest="
                f"{summary['digest'][:12]} sources={summary['adapter_sources']} "
                f"definitions={summary['definitions']} units={summary['selected_units']}")
        else:
            summary = verify_record(record, args.root, args.lock, require_digest=True)
            print("PASS dependency provenance verified digest="
                f"{summary['digest'][:12]} sources={summary['adapter_sources']} "
                f"definitions={summary['definitions']} units={summary['selected_units']}")
    except ValueError as error:
        raise SystemExit(f"FAIL dependency provenance: {error}")


if __name__ == "__main__":
    main()
