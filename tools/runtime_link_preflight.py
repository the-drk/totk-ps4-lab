#!/usr/bin/env python3
"""Link already-built x86-64 runtime objects and check the unresolved imports."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

if __package__:
    from .private_link_gate import file_digest, safe_relative, verify_manifest
else:
    from private_link_gate import file_digest, safe_relative, verify_manifest

ELF64_X86_64_REL = b"\x7fELF\x02\x01\x01"
SYMBOL = re.compile(r"[A-Za-z_.$][A-Za-z0-9_.$@]*")
INTERNAL = ("plat_", "lab_", "__wrap_", "__real_")


def symbols(plan, key):
    values = plan.get(key)
    if not isinstance(values, list) or any(
        not isinstance(value, str) or not SYMBOL.fullmatch(value) for value in values
    ) or len(values) != len(set(values)):
        raise ValueError(f"Expected unique symbol names in {key}")
    return set(values)


def input_kind(path):
    with path.open("rb") as stream:
        header = stream.read(20)
    if header.startswith(b"!<arch>\n"):
        return "archive"
    if header.startswith(b"!<thin>\n"):
        raise ValueError("Thin archives reference files outside the verified archive")
    if header.startswith(ELF64_X86_64_REL) and header[16:20] == b"\x01\x00\x3e\x00":
        return "object"
    raise ValueError("Expected an x86-64 ELF relocatable object or a regular archive")


def run(argv, log):
    process = subprocess.run(argv, capture_output=True)
    with log.open("ab") as stream:
        stream.write(process.stderr)
        if process.returncode:
            stream.write(process.stdout)
            raise ValueError("Linker or symbol inspection failed. See the local tool log.")
    return process.stdout.decode("utf-8", errors="replace")


def check(root, manifest, plan, output, linker, nm):
    if not isinstance(plan, dict) or plan.get("schema") != 1:
        raise ValueError("Expected link plan schema 1")
    if not isinstance(manifest, dict) or manifest.get("strict") is not True:
        raise ValueError("Link preflight requires a strict input inventory")
    before = verify_manifest(manifest, root)
    selected = plan.get("inputs")
    if not isinstance(selected, list) or not selected:
        raise ValueError("Select the link inputs in linker order")
    selected = [safe_relative(name).as_posix() for name in selected]
    if len(set(selected)) != len(selected) or set(selected) - {item["path"] for item in manifest["inputs"]}:
        raise ValueError("Selected inputs must be unique entries in the verified inventory")
    paths = [root.resolve() / name for name in selected]
    if input_kind(paths[0]) != "object":
        raise ValueError("Place the entry object first so the linker has a root")
    for path in paths[1:]:
        input_kind(path)
    required = symbols(plan, "required_definitions")
    allowed = {kind: symbols(plan, f"allowed_{kind}") for kind in ("strong", "weak")}
    if not required or any(name.startswith(INTERNAL) for names in allowed.values() for name in names):
        raise ValueError("Require entry definitions and resolve internal imports within the link")

    if root.resolve() == output.resolve() or root.resolve() in output.resolve().parents:
        raise ValueError("Keep output outside the private input inventory")
    output.mkdir(mode=0o700)
    log = output / "link-tools.log"
    with tempfile.TemporaryDirectory(dir=output) as temp:
        obj = Path(temp) / "combined.o"
        run([linker, "-r", "--fatal-warnings", "-o", str(obj),
             "--start-group", *map(str, paths), "--end-group"], log)
        if input_kind(obj) != "object":
            raise ValueError("Unexpected combined object format")
        undefined = {"strong": set(), "weak": set()}
        definitions = set()
        for line in run([nm, "--format=posix", "--extern-only", str(obj)], log).splitlines():
            if not line.strip():
                continue
            fields = line.split()
            if len(fields) < 2 or len(fields[1]) != 1 or fields[1] == "?":
                raise ValueError("Unrecognized symbol inventory")
            name, kind = fields[:2]
            if kind == "U":
                undefined["strong"].add(name)
            elif kind in ("w", "v"):
                undefined["weak"].add(name)
            elif kind in "TDBRSG":
                definitions.add(name)
        after = verify_manifest(manifest, root)
        if after != before:
            raise ValueError("Input inventory changed during link")
        differences = {
            kind: {"unexpected": sorted(undefined[kind] - allowed[kind]),
                   "absent": sorted(allowed[kind] - undefined[kind])}
            for kind in undefined
        }
        missing = sorted(required - definitions)
        passed = not missing and not any(names for diff in differences.values() for names in diff.values())
        report = {
            "schema": 1, "passed": passed, "inputs_digest": before["digest"], "selected": selected,
            "linker_sha256": file_digest(Path(linker))[1], "nm_sha256": file_digest(Path(nm))[1],
            "plan": plan, "undefined": {kind: sorted(names) for kind, names in undefined.items()},
            "differences": differences, "missing_strong_definitions": missing,
        }
        (output / "link-report.json").write_text(json.dumps(report, indent=2) + "\n")
        if not passed:
            raise ValueError("Symbol closure check failed. See the local link report.")
    return len(selected), len(undefined["strong"]), len(undefined["weak"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "manifest", "plan", "output", "linker", "nm"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    try:
        counts = check(args.root, json.loads(args.manifest.read_text()),
                       json.loads(args.plan.read_text()), args.output,
                       str(args.linker.resolve(strict=True)), str(args.nm.resolve(strict=True)))
    except (ValueError, OSError) as error:
        # Paths and detailed linker diagnostics belong in the private build tree.
        if isinstance(error, ValueError) and str(error).startswith(("Linker or", "Symbol closure")):
            parser.exit(1, f"FAIL runtime link preflight. {error}\n")
        parser.exit(1, "FAIL runtime link preflight. Check the local tool paths, inventory and plan.\n")
    print("PASS relocatable runtime link inputs=%d strong_imports=%d weak_imports=%d" % counts)


if __name__ == "__main__":
    main()
