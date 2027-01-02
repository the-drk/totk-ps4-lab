#!/usr/bin/env python3
"""Check the selected PS4 adapter archive and compare real executable imports."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess

if __package__:
    from .platform_coverage import provider_counts
    from .ps4_build_report import dynamic_undefined_symbols
else:
    from platform_coverage import provider_counts
    from ps4_build_report import dynamic_undefined_symbols


def verify_providers(symbols, required):
    counts = provider_counts(symbols)
    missing = set(required) - counts.keys()
    duplicate = {symbol for symbol, count in counts.items() if count != 1}
    unexpected = set(counts) - set(required)
    if missing or duplicate or unexpected:
        raise ValueError(f"adapter providers missing={sorted(missing)} duplicate={sorted(duplicate)} unexpected={sorted(unexpected)}")
    return sorted(counts)


def screen_instructions(disassembly):
    # Focused negative screen. AVX1 floating point and YMM moves are valid on
    # Jaguar. AVX2 widened integer operations, gathers, FMA and EVEX are not.
    checked = 0
    for line in disassembly.splitlines():
        match = re.match(r"^\s*[0-9a-fA-F]+:\s+([.\w]+)\s*(.*)", line)
        if not match:
            continue
        op, args = match.groups()
        checked += 1
        if (op.startswith(("vfm", "vfnm", "vpgather", "vgather", "vpbroadcast",
                           "vbroadcasti128", "vinserti128", "vextracti128", "vperm2i128",
                           "vpermd", "vpermps", "vpermq", "vpermpd", "vpmaskmov",
                           "vpsllv", "vpsrav", "vpsrlv"))
                or op.startswith("vp") and "ymm" in args and not op.startswith(
                    ("vpermil", "vperm2f128", "vptest"))
                or re.search(r"\b(zmm\d+|k[0-7])\b", args)):
            raise ValueError(f"unsupported instruction: {line.strip()}")
    if not checked:
        raise ValueError("empty instruction listing")
    return checked


def imports(report):
    if report.get("schema") != 1 or report.get("asset_free") is not True or not report.get("targets"):
        raise ValueError("invalid asset-free build report")
    result = {}
    for row in report["targets"]:
        name = row["target"]
        entries = row["executable_dynamic_undefined_symbols"]
        if name in result or not isinstance(entries, list) or not entries:
            raise ValueError(f"duplicate target or missing dynamic imports for {name}")
        result[name] = Counter((entry["name"], entry["binding"]) for entry in entries)
    return result


def compare(current, baseline):
    if current.keys() != baseline.keys():
        raise ValueError("target set differs from reviewed import baseline")
    for target, entries in current.items():
        old = baseline[target]
        if entries != old:
            raise ValueError(f"{target} dynamic import drift added={dict(entries - old)} removed={dict(old - entries)}")


def verify_media_imports(entries):
    required = {"scePadInit", "scePadOpen", "scePadReadState", "scePadClose",
                "sceAudioOutInit", "sceAudioOutOpen", "sceAudioOutOutput", "sceAudioOutClose",
                "sceUserServiceInitialize", "sceUserServiceGetInitialUser"}
    strong = {name for name, binding in entries if binding == "GLOBAL"}
    if required - strong:
        raise ValueError(f"Missing live device imports: {sorted(required - strong)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nm", default="llvm-nm-21")
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, help="previously reviewed ps4-build-report.json")
    parser.add_argument("--graphics", action="store_true", help="only check Vulkan probe imports")
    args = parser.parse_args()
    root = args.build.resolve()
    report = json.loads((root / "ps4-build-report.json").read_text())
    current = imports(report)
    required = ({"vulkan_draw_probe", "vulkan_present_probe"} if args.graphics else
                {"totk_lab_probe", "totk_lab_soak_probe", "totk_lab_diagnostic"})
    if not required <= current.keys() or current.keys() - required - (
            set() if args.graphics else {"totk_lab_media_diagnostic", "totk_lab_native_diagnostic"}):
        raise ValueError("unexpected PS4 target selection")
    for target, entries in current.items():
        if target == "totk_lab_media_diagnostic":
            verify_media_imports(entries)
        raw = subprocess.check_output(["readelf", "--wide", "--dyn-syms", str(root / target)], text=True)
        actual = dynamic_undefined_symbols(raw)
        if not actual or entries != Counter((e["name"], e["binding"]) for e in actual):
            raise ValueError(f"{target} report does not match executable")
        if any(name.startswith(("plat_", "lab_", "__wrap_", "__real_")) for name, _ in entries):
            raise ValueError(f"{target} unresolved lab or wrapper import")
    evidence = {"schema": 1, "report_sha256": hashlib.sha256((root / "ps4-build-report.json").read_bytes()).hexdigest(),
                "import_baseline": "unreviewed", "targets": sorted(current)}
    if not args.graphics:
        archive = root / "libps4_adapter_compile.a"
        baseline = Path(__file__).resolve().parents[1] / "ci/adapter-api-baseline.json"
        symbols = subprocess.check_output([args.nm, "--defined-only", str(archive)], text=True)
        providers = verify_providers(symbols, json.loads(baseline.read_text())["required_definitions"])
        text = subprocess.check_output(["objdump", "-d", "--no-show-raw-insn", str(archive)], text=True)
        evidence.update(providers=providers, instructions_screened=screen_instructions(text),
                        archive_sha256=hashlib.sha256(archive.read_bytes()).hexdigest())
    if args.baseline:
        if args.baseline.samefile(root / "ps4-build-report.json"):
            raise ValueError("use an independent reviewed report")
        previous = args.baseline.read_bytes()
        compare(current, imports(json.loads(previous)))
        evidence["import_baseline"] = hashlib.sha256(previous).hexdigest()
    (root / "m2-checks.json").write_text(json.dumps(evidence, indent=2) + "\n")
    print(f"Checked {len(current)} executables, import baseline {evidence['import_baseline']}")


if __name__ == "__main__":
    main()
