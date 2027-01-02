"""Inventory the native hosted codec fixture after a trusted Linux Ninja build."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def selection(build, deps, libraries):
    cache = {}
    for line in (build / "CMakeCache.txt").read_text().splitlines():
        match = re.fullmatch(r"LAB_(OPUS|VPX)_(INCLUDE_DIR|LIBRARY):[^=]+=(.+)", line)
        if match:
            cache[match[1].lower(), match[2]] = Path(match[3]).resolve(strict=True)
    files = {}
    for name, headers in (("opus", ("opus.h",)), ("vpx", ("vpx_decoder.h", "vpx_encoder.h"))):
        root = (cache[name, "INCLUDE_DIR"] / name).resolve(strict=True)
        for line in deps.splitlines():
            path = Path(line.strip())
            if path.parent.name != name or path.suffix != ".h":
                continue
            actual = (build / path).resolve(strict=True)
            if actual.parent != root:
                raise ValueError(f"Unexpected {name} header location")
            files[f"{name}/{path.name}"] = actual
        if any(f"{name}/{leaf}" not in files for leaf in headers):
            raise ValueError(f"Missing {name} headers in Ninja dependencies")
        for target, listing in libraries.items():
            paths = re.findall(rf"^\s*lib{name}\.so[.\d]* => (/.*) \(0x[0-9a-f]+\)$", listing, re.M)
            expected = cache[name, "LIBRARY"]
            if len(paths) != 1 or Path(paths[0]).resolve(strict=True) != expected:
                raise ValueError(f"{target} resolves a different or missing {name} library")
            files[expected.name] = expected
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--vulkan", action="store_true")
    args = parser.parse_args()
    build = args.build.resolve(strict=True)
    targets = ["vulkan_draw_probe", "vulkan_draw_kit_contract"] if args.vulkan else ["codec_contract"]
    deps = ""
    for unit in ("src/experimental/codec_session.c", "tests/codec_fixture.c"):
        obj = f"CMakeFiles/lab_codec_fixture.dir/{unit}.o"
        report = subprocess.check_output(["ninja", "-t", "deps", obj], cwd=build, text=True)
        if "(VALID)" not in report:
            raise ValueError(f"Stale dependencies for {unit}")
        deps += report
    listings = {name: subprocess.check_output(["ldd", str(build / name)], text=True) for name in targets}
    files = selection(build, deps, listings)
    files.update({name: build / name for name in targets})
    hashes = {key: hashlib.sha256(path.read_bytes()).hexdigest() for key, path in sorted(files.items())}
    result = {"schema": 1, "scope": "hosted shared libraries and headers", "sha256": hashes}
    (build / "codec-inputs.json").write_text(json.dumps(result, indent=2) + "\n")
    print(f"PASS {len(files)} hosted files including loaded libopus and libvpx")


if __name__ == "__main__":
    main()
