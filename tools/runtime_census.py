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

from platform_coverage import external_declarations, defined_symbols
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


def service_index(units, missing, groups):
    """Invert observed strong imports. Absent consumers can be hidden by earlier errors."""
    owner = {}
    for group, symbols in groups.items():
        for symbol in symbols:
            if symbol in owner:
                raise ValueError(f"Duplicate service group for {symbol}")
            owner[symbol] = group
    consumers = {symbol: [] for symbol in missing}
    weak = {}
    for unit in units:
        if unit["outcome"] != "compiled":
            continue
        for symbol in unit["missing_platform"]:
            consumers.setdefault(symbol, []).append(unit["source"])
        for symbol in unit["weak_unresolved"]:
            if symbol.startswith("plat_"):
                weak.setdefault(symbol, []).append(unit["source"])
    services = [{"symbol": symbol, "group": owner.get(symbol, "Unclassified"),
                 "declared": symbol in missing, "consumers": sorted(names)}
                for symbol, names in sorted(consumers.items())]
    observed = [entry for entry in services if entry["consumers"]]
    return {"missing_external_count": len(missing),
            "observed_strong_count": len(observed),
            "observed_by_group": dict(sorted(Counter(s["group"] for s in observed).items())),
            "unclassified": sorted(set(consumers) - set(owner)),
            "weak_references": {k: sorted(v) for k, v in sorted(weak.items())},
            "services": services}


# Classify external imports only after accounting for cross-unit references.
# Unknowns stay visible rather than being assumed to come from the C library.
SYSTEM = set("""
_Exit __cpu_features2 __cpu_model __ctype_b_loc __ctype_tolower_loc __ctype_toupper_loc
__isoc99_sscanf __udivti3 _setjmp abort atan atexit bcmp calloc closedir cos cosf exp
fclose fflush fgets fopen fprintf fputc fputs fread free fseek fseeko ftell ftello fwrite
getenv log10f log2 log2f longjmp lrint lrintf malloc memchr memcmp memcpy memmove memset
opendir powf printf putc putchar puts qsort readdir realloc remove sin sinf snprintf sprintf
sqrt sqrtf stderr stdout strcasecmp strcat strchr strcmp strcpy strcspn strdup strlen
strncasecmp strncmp strncpy strrchr strspn strstr strtod strtok strtok_r strtol strtoll
strtoul strtoull time vsnprintf
""".split())
DEPENDENCIES = {
    "M5 compressed resources": ("ZSTD_",),
    "M3 memory": ("mem_",),
    "M5 loader and storage": ("ldr_", "fs_", "romfs_", "quicksave_"),
    "M6/M7 graphics": ("gfx_", "vk_", "frame_step_"),
    "M8 input and media": ("audio_", "ikb_", "input_", "menu_", "movie_", "rumble_", "text_entry_"),
    "Runtime integration": ("rt_", "flight_", "g_fnprof", "sysinfo_"),
}


def import_index(units, groups):
    owners = {symbol: group for group, names in groups.items() for symbol in names}
    providers, fallbacks, strong, weak = {}, {}, {}, {}
    for unit in units:
        if unit["outcome"] != "compiled":
            continue
        for symbol in unit["exports"]:
            providers.setdefault(symbol, []).append(unit["source"])
        for symbol in unit.get("weak_exports", []):
            fallbacks.setdefault(symbol, []).append(unit["source"])
        for symbol in unit["missing_platform"] + unit["other_unresolved"]:
            strong.setdefault(symbol, []).append(unit["source"])
        for symbol in unit["weak_unresolved"]:
            weak.setdefault(symbol, []).append(unit["source"])
    rows = []
    for symbol in sorted(strong.keys() | weak.keys()):
        candidates = sorted(providers.get(symbol, []))
        weak_candidates = sorted(fallbacks.get(symbol, []))
        if candidates:
            group = "Runtime peer"
        elif weak_candidates:
            group = "Weak fallback only"
        elif symbol in owners:
            group = owners[symbol]
        elif symbol in SYSTEM:
            group = "Host C, math or compiler runtime"
        elif symbol not in strong:
            group = "Optional weak reference"
        else:
            group = next((name for name, prefixes in DEPENDENCIES.items()
                          if symbol.startswith(prefixes)), "Unclassified")
        rows.append({"symbol": symbol, "group": group, "providers": candidates, "weak_providers": weak_candidates,
                     "strong_consumers": sorted(strong.get(symbol, [])),
                     "weak_consumers": sorted(weak.get(symbol, []))})
    return {"duplicate_strong": {name: sorted(files) for name, files in sorted(providers.items())
                                 if len(files) > 1},
            "groups": dict(sorted(Counter(r["group"] for r in rows).items())),
            "unclassified": [r["symbol"] for r in rows if r["group"] == "Unclassified"],
            "imports": rows}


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
    symbols = command("nm", "--defined-only", *map(str, args.adapter_objects))
    available = definitions(symbols)
    header = reference / "runtime/platform/platform.h"
    externals = external_declarations(command(args.compiler, "-E", "-P", "-x", "c", str(header)))
    groups = json.loads((root / "ci/runtime-service-groups.json").read_text())
    missing = externals - defined_symbols(symbols)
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
            exported = command("nm", "-g", "--defined-only", str(obj))
            weak_defs = set(re.findall(r"(?m)^\s*[0-9a-fA-F]+\s+[WV]\s+(\S+)\s*$", exported))
            unit["exports"] = sorted(definitions(exported) - weak_defs)
            unit["weak_exports"] = sorted(weak_defs)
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
    inventory = service_index(units, missing, groups)
    report = {"schema": 1, "import_index": import_index(units, groups),
              "platform_services": inventory, "reference_commit": actual,
              "source_commit": command("git", "-C", str(root), "rev-parse", "HEAD"),
              "source_status": command("git", "-C", str(root), "status", "--porcelain"),
              "compiler": compiler, "compile_flags": FLAGS, "counts": counts, "units": units,
              "reference_inputs": inputs,
              "tool_inputs": [identity(root / name, root) for name in
                              ("tools/runtime_census.py", "tools/runtime_object_audit.py", "tools/platform_coverage.py",
                               "ci/runtime-service-groups.json", "sources.lock.json")],
              "adapter_inputs": [identity(path.resolve()) for path in args.adapter_objects],
              "limitations": "Informational Linux standalone compilation, not a link or regression gate. "
                  "Each failed unit reports only the first compiler-visible blockers; categories depend on installed headers. "
                  "Adapter satisfaction is symbol presence, not behavioral compatibility. No generated-header substitutes, "
                  "ISA audit, PS4 execution, game boot or performance evidence."}
    (output / "runtime-census.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(counts, indent=2))
    print(f"{inventory['observed_strong_count']} distinct strong platform gaps observed, "
          f"{len(missing)} external functions missing, {len(inventory['unclassified'])} unclassified")
    if not counts.get("compiled"):
        raise SystemExit("No units compiled; inspect invocation and diagnostics")


if __name__ == "__main__":
    main()
