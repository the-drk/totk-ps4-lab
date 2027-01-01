#!/usr/bin/env python3
"""Fingerprint explicit SDK inputs only; never install tools or scan game paths.

Manifests are private build evidence, not distributable SDK contents or a complete
hermetic-build attestation. Capture and verification never execute SDK programs.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

TOOLS = ("clang-21", "clang++-21", "ld.lld-21", "llvm-nm-21", "cmake", "ninja")
TREES = {"kit": ("runtime", "toolchain"),
         "sdk": ("include", "lib", "cmake"),
         "sysroot": ("include/c++/v1", "libc-overlay")}
FILES = {"kit": ("ps4-kit.cmake",),
         "sdk": ("link.x", "bin/ld.lld", "bin/llvm-ar", "bin/llvm-ranlib",
                 "bin/create-fself", "bin/linux/create-gp4", "bin/linux/PkgTool.Core"),
         "sysroot": ("lib/libc++.a", "lib/libc++abi.a")}


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


def inventory(roots, tools, archives=(), graphics=None, runtime=None):
    entries = {}

    def add(label, path):
        if not path.is_file():
            raise ValueError(f"Missing toolchain file: {label}")
        entries[label] = {"bytes": path.stat().st_size, "sha256": digest(path)}

    def add_input(label, path):
        add(label, path)
        if path.suffix != ".a":
            return
        with path.open("rb") as stream:
            if stream.read(8) != b"!<thin>\n":
                return
        archiver = shutil.which("ar")
        if not archiver:
            raise ValueError("ar is required to inventory thin archive members")
        if "host/ar" not in entries:
            add("host/ar", Path(archiver))
        # GNU ar reports member paths relative to its working directory,
        # including the archive's directory prefix for relative archive names.
        try:
            members = subprocess.check_output(
                [archiver, "t", str(path.resolve())], cwd=path.parent, text=True,
                stderr=subprocess.PIPE,
            ).splitlines()
        except subprocess.CalledProcessError as exc:
            raise ValueError(f"Cannot list thin archive members: {label}") from exc
        for index, name in enumerate(members):
            member = path.parent / name
            if member.suffix not in (".o", ".obj"):
                raise ValueError(f"Expected an object member in thin archive: {label}")
            add(f"{label}/member/{index}", member)

    for name, root in roots.items():
        for relative in FILES[name]:
            add_input(f"{name}/{relative}", root / relative)
        for relative in TREES[name]:
            directory = root / relative
            if not directory.is_dir():
                raise ValueError(f"Missing toolchain directory: {name}/{relative}")
            # No directory-symlink traversal. File symlinks (common SDK aliases)
            # hash their effective bytes; external dependencies remain a limitation.
            for path in sorted(directory.rglob("*")):
                if path.is_file():
                    add_input(f"{name}/{path.relative_to(root).as_posix()}", path)
    if runtime:
        # Pin only the explicit SDK dependency files. Do not walk source or
        # game trees. Capture the selection itself to bind paths as well.
        add("runtime/selection", runtime)
        selection = json.loads(runtime.read_text())
        required = {"vma": ("vk_mem_alloc.h",), "opus": ("opus.h", "libopus.a"),
                    "vpx": ("vpx_decoder.h", "libvpx.a"), "zstd": ("zstd.h", "libzstd.a")}
        if not isinstance(selection, dict) or selection.keys() != required.keys():
            raise ValueError("Expected VMA, Opus, VPX and Zstandard selections")
        for name, mandatory in required.items():
            paths = selection[name]
            if not isinstance(paths, list) or not all(isinstance(v, str) for v in paths):
                raise ValueError(f"Invalid {name} file selection")
            names = set()
            for value in paths:
                path = Path(value)
                if (not path.is_absolute() or path.name in names or
                        path.suffix not in (".h", ".hpp", ".a")):
                    raise ValueError(f"Invalid {name} file selection")
                names.add(path.name)
                add_input(f"runtime/{name}/{path.name}", path)
            if not set(mandatory) <= names:
                raise ValueError(f"Incomplete {name} file selection")
    if graphics:
        add("graphics/selection", graphics)
        lines = graphics.read_text().splitlines()
        if len(lines) < 4:
            raise ValueError("Incomplete graphics selection")
        validator, include = map(Path, lines[:2])
        if not validator.is_absolute() or not include.is_absolute():
            raise ValueError("Expected absolute graphics tool and include paths")
        add("graphics/glslangValidator", validator)
        for name in ("ps4_vk_wsi.cpp", "ps4_vk_wsi.h"):
            add("kit/gpu/" + name, roots["kit"] / "gpu" / name)
        if not (include / "vulkan/vulkan.h").is_file():
            raise ValueError("Missing Vulkan headers")
        for directory in ("vulkan", "vk_video"):
            for header in sorted((include / directory).rglob("*.h")):
                add("graphics/" + header.relative_to(include).as_posix(), header)
        selected = set(archives)
        for probe in ("vulkan_draw_probe", "vulkan_present_probe"):
            if lines[2:3] != [f"[{probe}]"]:
                raise ValueError(f"Missing graphics target {probe}")
            del lines[2]
            libraries = []
            while len(lines) > 2 and not lines[2].startswith("["):
                path = Path(lines.pop(2))
                if not path.is_absolute() or path.suffix != ".a":
                    raise ValueError("Invalid graphics archive path")
                libraries.append(path)
            if not {"libvulkan_radeon.a", "libz.a"} <= {p.name for p in libraries}:
                raise ValueError(f"Missing RADV or zlib archive for {probe}")
            selected.update(libraries)
        if len(lines) != 2:
            raise ValueError("Unexpected graphics target")
        archives = sorted(selected)
    for path in archives:
        if path.suffix != ".a":
            raise ValueError("Explicit archive inputs must end in .a")
        add_input(f"archive/{path}", path)
    for name, path in tools.items():
        add(f"host/{name}", Path(path))
    return entries


def git_identity(kit):
    def git(*args):
        return subprocess.check_output(["git", "-C", str(kit), *args])
    return {"head": git("rev-parse", "HEAD").decode().strip(),
            "status": git("status", "--porcelain", "--untracked-files=normal").decode(),
            "diff_sha256": hashlib.sha256(git("diff", "HEAD", "--binary")).hexdigest()}


def capture(roots, tools, archives=(), graphics=None, runtime=None):
    return {"schema": 1, "roots": {k: str(v) for k, v in roots.items()},
            "tools": tools, "kit": git_identity(roots["kit"]),
            "files": inventory(roots, tools, archives, graphics, runtime),
            "limitations": "Selected SDK/sysroot/kit and executable bytes only. Excludes host shared libraries, compiler resource headers, environment, ignored kit inputs outside selected trees and packaging runtime dependencies. Not a hermetic or reproducible-build attestation, package authorization or console validation."}


def verify(expected, roots, tools, archives=(), graphics=None, runtime=None):
    actual = capture(roots, tools, archives, graphics, runtime)
    if expected.get("schema") != 1:
        raise ValueError("Unsupported manifest schema")
    if expected["files"] != actual["files"] or expected["kit"] != actual["kit"]:
        before, after = expected["files"], actual["files"]
        changed = sorted(k for k in before.keys() | after.keys() if before.get(k) != after.get(k))
        raise ValueError(f"Toolchain drift: {len(changed)} file(s); kit state matches: {expected['kit'] == actual['kit']}")
    return actual


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("capture", "verify"))
    parser.add_argument("--kit", type=Path, required=True)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--sysroot", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--archive", type=Path, action="append", default=[],
                        help="Explicit local toolchain archive to include, repeat for each input")
    parser.add_argument("--graphics", type=Path, help="CMake graphics-inputs.txt for both PS4 Vulkan probes")
    parser.add_argument("--runtime-deps", type=Path, help="explicit local VMA, Opus, VPX and Zstandard JSON selection")
    args = parser.parse_args()
    roots = {name: getattr(args, name).resolve() for name in TREES}
    archives = sorted(set(path.absolute() for path in args.archive))
    tools = {name: shutil.which(name) for name in TOOLS}
    if not all(tools.values()):
        parser.error("Required host tool missing")
    if args.mode == "capture":
        report = capture(roots, tools, archives, args.graphics, args.runtime_deps)
        # A reviewed baseline must never be silently overwritten.
        args.manifest.parent.mkdir(parents=True, exist_ok=True)
        with args.manifest.open("x", encoding="utf-8") as stream:
            stream.write(json.dumps(report, indent=2, sort_keys=True) + "\n")
    else:
        report = verify(json.loads(args.manifest.read_text()), roots, tools, archives, args.graphics, args.runtime_deps)
    print(f"PASS {args.mode}: {len(report['files'])} selected input files; manifest SHA-256 {digest(args.manifest)}")


if __name__ == "__main__":
    main()
