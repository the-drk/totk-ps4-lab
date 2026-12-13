#!/usr/bin/env python3
"""Informational, asset-free compile census of every pinned runtime/*.c unit.

Adapted from the census idea on feature/fiber-contract (80bef7d). No generated
headers, platform stubs, SDK installation or runtime execution are supplied.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess

from runtime_object_audit import classify, definitions, undefined_symbols

FLAGS = ["-O1", "-g", "-march=btver2", "-mno-avx2", "-mno-fma",
         "-fno-strict-aliasing", "-Werror=implicit-function-declaration",
         "-Werror=incompatible-pointer-types"]
GENERATED = {"layout.h", "romfs_config.h"}
THIRD_PARTY = ("SDL", "vulkan/", "volk", "zstd", "opus/", "vpx/", "discord", "renderdoc")
WINDOWS = ("windows", "winsock", "d3d", "dxgi", "io.h", "intrin.h")


def command(*args):
    return subprocess.check_output(list(args), text=True).strip()


def identity(path, base=None):
    return {"path": str(path.relative_to(base) if base else path),
            "bytes": path.stat().st_size,
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def classify_failure(stderr):
    headers = sorted(set(re.findall(r"fatal error: ['<]([^'>]+)[>'] file not found", stderr)))
    if not headers:
        return "other_compile_error", headers
    if any(header in GENERATED for header in headers):
        return "generated_header", headers
    if any(header.lower().startswith(WINDOWS) for header in headers):
        return "windows_header", headers
    if any(header.startswith(THIRD_PARTY) for header in headers):
        return "third_party_header", headers
    return "other_missing_header", headers


def validate_reference(reference, expected):
    actual = command("git", "-C", str(reference), "rev-parse", "HEAD")
    if actual != expected:
        raise ValueError("Reference commit does not match source lock")
    # Include ignored files: an ignored layout.h can still affect compilation.
    if command("git", "-C", str(reference), "status", "--porcelain", "--untracked-files=all", "--ignored"):
        raise ValueError("Reference contains modified, untracked or ignored inputs")
    return actual


def prepare_output(output, reference):
    output, reference = output.resolve(), reference.resolve()
    if output == reference or reference in output.parents:
        raise ValueError("Output must be outside the read-only reference")
    # Never overwrite stale objects, diagnostics, or unrelated user files.
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError("Census output must be empty")
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--adapter-objects", type=Path, nargs="+", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--compiler", default="clang")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    reference = args.reference.resolve()
    lock = root / "sources.lock.json"
    expected = json.loads(lock.read_text())["sources"]["pc-recomp"]["commit"]
    actual = validate_reference(reference, expected)
    output = prepare_output(args.output, reference)
    compiler = command(args.compiler, "--version")
    available = definitions(command("nm", "--defined-only", *map(str, args.adapter_objects)))
    sources = sorted((reference / "runtime").glob("*.c"))
    if not sources:
        raise ValueError("No runtime sources found")
    # Hash every tracked reference input, including transitive headers, not just .c files.
    tracked = subprocess.check_output(["git", "-C", str(reference), "ls-files", "-z"])
    inputs = [identity(reference / name.decode(), reference) for name in tracked.split(b"\0") if name]
    units = []
    for source in sources:
        obj = output / (source.name + ".o")
        argv = [args.compiler, *FLAGS, "-I", str(reference / "runtime"), "-c", str(source), "-o", str(obj)]
        result = subprocess.run(argv, capture_output=True, text=True)
        log = output / (source.name + ".log")
        log.write_text(result.stdout + result.stderr)
        unit = {"source": source.name, "command": argv, "returncode": result.returncode,
                "diagnostics": identity(log, output)}
        if result.returncode:
            unit["outcome"], unit["missing_headers"] = classify_failure(result.stderr)
        else:
            unit["outcome"] = "compiled"
            unit["object"] = identity(obj, output)
            raw = command("nm", "-u", str(obj))
            symbols = output / (source.name + ".undefined.txt")
            symbols.write_text(raw + "\n")
            strong, weak = undefined_symbols(raw)
            unit.update(classify(strong, available))
            unit["weak_unresolved"] = sorted(weak)
            unit["symbols"] = identity(symbols, output)
        units.append(unit)
    # Fail if the reference changed while compiling; no report may claim pinned bytes.
    validate_reference(reference, expected)
    if inputs != [identity(reference / item["path"], reference) for item in inputs]:
        raise ValueError("Reference bytes changed during census")
    counts = dict(sorted(Counter(unit["outcome"] for unit in units).items()))
    report = {"schema": 1, "reference_commit": actual,
              "source_commit": command("git", "-C", str(root), "rev-parse", "HEAD"),
              "source_status": command("git", "-C", str(root), "status", "--porcelain"),
              "compiler": compiler, "compile_flags": FLAGS, "counts": counts, "units": units,
              "reference_inputs": inputs,
              "tool_inputs": [identity(root / name, root) for name in
                              ("tools/runtime_census.py", "tools/runtime_object_audit.py", "sources.lock.json")],
              "adapter_inputs": [identity(path.resolve()) for path in args.adapter_objects],
              "limitations": "Informational Linux standalone compilation, not a link or regression gate. "
                  "Each failed unit reports only the first compiler-visible blockers; categories depend on installed headers. "
                  "Adapter satisfaction is symbol presence, not behavioral compatibility. No generated-header substitutes, "
                  "ISA audit, PS4 execution, game boot or performance evidence."}
    (output / "runtime-census.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(counts, indent=2))
    if not counts.get("compiled"):
        raise SystemExit("No units compiled; inspect invocation and diagnostics")


if __name__ == "__main__":
    main()
