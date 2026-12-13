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


def inventory(roots, tools):
    entries = {}
    def add(label, path):
        if not path.is_file():
            raise ValueError(f"Missing toolchain file: {label}")
        entries[label] = {"bytes": path.stat().st_size, "sha256": digest(path)}
    for name, root in roots.items():
        for relative in FILES[name]:
            add(f"{name}/{relative}", root / relative)
        for relative in TREES[name]:
            directory = root / relative
            if not directory.is_dir():
                raise ValueError(f"Missing toolchain directory: {name}/{relative}")
            # No directory-symlink traversal. File symlinks (common SDK aliases)
            # hash their effective bytes; external dependencies remain a limitation.
            for path in sorted(directory.rglob("*")):
                if path.is_file():
                    add(f"{name}/{path.relative_to(root).as_posix()}", path)
    for name, path in tools.items():
        add(f"host/{name}", Path(path))
    return entries


def git_identity(kit):
    def git(*args):
        return subprocess.check_output(["git", "-C", str(kit), *args])
    return {"head": git("rev-parse", "HEAD").decode().strip(),
            "status": git("status", "--porcelain", "--untracked-files=normal").decode(),
            "diff_sha256": hashlib.sha256(git("diff", "HEAD", "--binary")).hexdigest()}


def capture(roots, tools):
    return {"schema": 1, "roots": {k: str(v) for k, v in roots.items()},
            "tools": tools, "kit": git_identity(roots["kit"]),
            "files": inventory(roots, tools),
            "limitations": "Selected SDK/sysroot/kit and executable bytes only. Excludes host shared libraries, compiler resource headers, environment, ignored kit inputs outside selected trees and packaging runtime dependencies. Not a hermetic or reproducible-build attestation, package authorization or console validation."}


def verify(expected, roots, tools):
    actual = capture(roots, tools)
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
    args = parser.parse_args()
    roots = {name: getattr(args, name).resolve() for name in TREES}
    tools = {name: shutil.which(name) for name in TOOLS}
    if not all(tools.values()):
        parser.error("Required host tool missing")
    if args.mode == "capture":
        report = capture(roots, tools)
        # A reviewed baseline must never be silently overwritten.
        args.manifest.parent.mkdir(parents=True, exist_ok=True)
        with args.manifest.open("x", encoding="utf-8") as stream:
            stream.write(json.dumps(report, indent=2, sort_keys=True) + "\n")
    else:
        report = verify(json.loads(args.manifest.read_text()), roots, tools)
    print(f"PASS {args.mode}: {len(report['files'])} selected input files; manifest SHA-256 {digest(args.manifest)}")


if __name__ == "__main__":
    main()
