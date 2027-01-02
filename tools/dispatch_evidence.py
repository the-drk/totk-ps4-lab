#!/usr/bin/env python3
"""Validate exact dispatcher coverage and retain original/pinned input identities."""
import argparse
import json
from pathlib import Path
from hosted_evidence import artifact, build_configuration, command, junit_summary
from check_runtime_dispatch import CASES
from check_runtime_hostfn import CASES as HOST_CASES

REQUIRED = {f"upstream_runtime_{unit}_{profile}_{mode}"
            for unit in ("dispatch", "hostfn") for profile in ("mode", "native_page") for mode in range(3)} | {
    *(f"upstream_runtime_kernel16_mode_{mode}" for mode in range(3)),
    "upstream_runtime_kernel16_restart",
    "upstream_runtime_kernel16_ps4_storage_restart",
    "upstream_runtime_kernel16_ps4_storage_before_ready",
    "upstream_runtime_kernel16_ps4_storage_after_ready",
    *(f"upstream_runtime_kernel16_{variant}_{case}"
      for variant in ("integrated", "integrated_serialized")
      for case in ("mode_0", "mode_1", "mode_2", "restart", "inherit", "loader", "session")),
    "upstream_runtime_kernel16_inherit_baseline", "upstream_runtime_kernel16_inherit_backport",
    *(f"upstream_runtime_reroute16_mode_{mode}" for mode in range(3)),
    "upstream_runtime_reroute16_failure_contract",
    "upstream_runtime_dispatch_reject", "upstream_runtime_hostfn_reject", "upstream_runtime_fs_host_contract",
    "upstream_runtime_fs_host_recovery",
    "upstream_runtime_fs_host_superseded_recovery", "upstream_runtime_fs_host_close_race",
    "upstream_runtime_fs_host_unsynced_publish",
    *(f"upstream_runtime_fs_host_{variant}_{kind}"
      for variant in ("combined", "combined_serialized") for kind in ("recovery", "close_race")),
    "upstream_runtime_fs_host_serialized_contract", "upstream_runtime_fs_host_serialized_recovery",
    "upstream_runtime_fs_host_serialized_rename",
    "upstream_memory_alloc_contract", "upstream_memory_alloc_failure_contract"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    tests = junit_summary(args.build / "dispatch.xml", REQUIRED)
    reference = root / "refs/pc-recomp"
    lock = json.loads((root / "sources.lock.json").read_text())["sources"]["pc-recomp"]["commit"]
    actual = command("git", "-C", str(reference), "rev-parse", "HEAD")
    if actual != lock or command("git", "-C", str(reference), "status", "--porcelain"):
        raise ValueError("Reference differs from clean pinned source")
    if command("git", "status", "--porcelain", "--untracked-files=no"):
        raise ValueError("Tracked laboratory inputs changed")
    controls = json.loads((args.build / "dispatch-fatal-controls/fatal-controls.json").read_text())
    expected = [{"case": name, "exit": 70, "diagnostic": diagnostic} for name, diagnostic in CASES.items()]
    if controls != expected:
        raise ValueError("Incomplete fatal controls")
    host_controls = json.loads((args.build / "hostfn-fatal-controls/fatal-controls.json").read_text())
    if host_controls != [{"case": name, "exit": 70, "diagnostic": text} for name, text in HOST_CASES.items()]:
        raise ValueError("Incomplete host registry fatal controls")
    native_units = ("native_arena16", "native_reroute16", "native_fs16", "native_vm16", "native_layout16", "native_image16",
                    "native_dirty16", "native_invalidate16", "native_commit16", "vm_epoch")
    adapters = ("memory_alloc", "fs_query", "file", "clock", "time", "sync",
                "thread", "process", "alloc", "thread_identity")
    inputs = [reference / "runtime/dispatch.c", reference / "runtime/fs_host.c",
              root / "tools/check_runtime_save_recovery.py",
              root / "patches/fs-host-superseded-save.patch",
              root / "patches/fs-host-handle-close.patch", root / "tools/check_runtime_close_race.py",
              root / "patches/fs-host-ready-published.patch",
              root / "patches/fs-host-save-combined.patch",
              args.build / "fs_host_combined_candidate.c",
              args.build / "fs_host_close_candidate.c",
              args.build / "fs_host_unsynced_candidate.c",
              args.build / "fs_host_recovery_candidate.c",
              root / "tools/check_runtime_kernel16_restart.py",
              root / "tools/check_runtime_kernel16_loader.py", root / "tests/runtime_kernel16_loader.h",
              root / "tools/check_runtime_kernel16_session.py", root / "tests/runtime_kernel16_session.h",
              *(root / f"src/experimental/{unit}.{ext}"
                for unit in ("module_manifest", "module_symbols", "romfs_index", "resource_cache",
                             "media_pcm", "media_session", "pad_report", "audio_grain")
                for ext in ("c", "h")),
              root / "src/platform/file_length.h",
              root / "patches/kernel-inherit-range-check.patch",
              args.build / "kernel_inherit_candidate.c",
              root / "tests/fs_rename_serialized_contract.c",
              *(root / f"src/platform/{unit}_posix.c" for unit in adapters),
              *(root / f"src/experimental/{unit}.{ext}" for unit in native_units for ext in ("c", "h")),
              reference / "runtime/kernel.c", reference / "runtime/kernel.h",
              reference / "runtime/ipc.c", reference / "runtime/ipc.h",
              root / "src/experimental/intr_posix.c", root / "src/platform/identity_posix.c",
              *sorted((root / "tests").glob("runtime_kernel16*.c")),
              root / "src/experimental/fiber_posix.c", root / "src/experimental/fiber_switch_x86_64.S",
              root / "src/experimental/fiber_fault.h", root / "CMakeLists.txt",
              *sorted((root / "tests").glob("runtime_reroute16*.[ch]")),
              *sorted((root / "tests").glob("runtime_fs*.[ch]")),
              root / "tests/runtime_native_page_support.c",
              reference / "runtime/hostfn.c", *sorted((root / "tests").glob("runtime_hostfn*.c")),
              *sorted((root / "tests").glob("runtime_dispatch*.c")),
              *sorted((root / "tests").glob("memory_alloc*.c"))]
    binaries = [args.build / name for name in ("runtime_dispatch_contract", "runtime_dispatch_reject",
                                              "runtime_fs_host_contract", "runtime_reroute16_contract",
                                              "runtime_fs_host_recovery_candidate", "runtime_fs_host_close_candidate",
                                              "runtime_fs_host_unsynced_candidate",
                                              "runtime_fs_host_combined_candidate",
                                              "runtime_fs_host_combined_serialized_candidate",
                                              "runtime_fs_host_serialized_contract", "fs_rename_serialized_contract",
                                              "runtime_reroute16_failure_contract", "runtime_kernel16_contract",
                                              "runtime_kernel16_inherit_candidate",
                                              "runtime_kernel16_integrated_candidate",
                                              "runtime_kernel16_integrated_serialized_candidate",
                                              "memory_alloc_contract", "memory_alloc_failure_contract",
                                              "runtime_hostfn_contract", "runtime_hostfn_reject",
                                              "runtime_dispatch_native_page", "runtime_hostfn_native_page")]
    report = {"schema": 1, "source_commit": command("git", "rev-parse", "HEAD"),
              "reference_commit": actual, "tests": tests, "fatal_controls": controls,
              "hostfn_fatal_controls": host_controls,
              "build_configuration": build_configuration(args.build / "CMakeCache.txt"),
              "compiler": command("clang", "--version").splitlines()[0],
              "inputs": [artifact(path) for path in inputs], "binaries": [artifact(path) for path in binaries],
              "repetitions_requested": 10,
              "limitations": "Hosted synthetic inputs. Only kernel16 uses the pinned scheduler. Layout, RomFS, logging, SVC routing and loading use fixtures. "
                  "JUnit retains final outcomes, not each repetition. No SDK, console or game boot proof."}
    (args.build / "evidence.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PASS exact executable coverage, fatal controls and clean pinned identities")


if __name__ == "__main__":
    main()
