# Real filesystem host runtime slice

The `upstream_runtime_fs_host_contract` target compiles and executes three
**unmodified pinned runtime units** together—`refs/pc-recomp/runtime/fs_host.c`,
`dispatch.c`, and `hostfn.c`—linked directly against ten production
`src/platform/*.c` POSIX adapters and an explicitly test-only support file.

## Units and adapters linked

- Pinned runtime (compiled unmodified with Clang Jaguar flags `-march=btver2
  -mno-avx2 -mno-fma -fno-strict-aliasing`):
  - `refs/pc-recomp/runtime/fs_host.c` (with target-local Clang diagnostic
    suppressions `-Wno-bitwise-instead-of-logical` and
    `-Wno-missing-field-initializers`)
  - `refs/pc-recomp/runtime/hostfn.c`
  - `refs/pc-recomp/runtime/dispatch.c`
- Production POSIX adapters (`src/platform/`): `memory_alloc_posix.c`,
  `fs_query_posix.c`, `file_posix.c`, `clock_posix.c`, `time_posix.c`,
  `sync_posix.c`, `thread_posix.c`, `process_posix.c`, `alloc_posix.c`, and
  `thread_identity_posix.c`.
- Test-only fixtures (`tests/runtime_fs_host_support.c`, excluded from
  production archives): provides `rt_config()`, `rt_logf()`, `account_uid()`,
  dummy loader symbols, simple `mem_kernel_alloc`/`free` and `mem_thaw` /
  `mem_heap_commit` counters, `plat_temp_dir()`, and a minimal synthetic
  read-only RomFS backend (`romfs_mount`, `romfs_open`, `romfs_read`,
  `romfs_list`, `romfs_unmount`, `fs_init`, etc.) in place of `romfs.c` (which
  remains blocked on generated `romfs_config.h`).

## What the contract exercises

`tests/runtime_fs_host_contract.c` resolves 48 `nn::fs` `HOST_OVERRIDE`
functions registered by `fs_host.c`, installs them via `hostfn_register()` +
`hostfn_seal()` alongside a minimal synthetic `RtModule`, and invokes every call
through `rt_call()`:

- Save mount, duplicate-mount rejection, `IsSaveDataExisting` variants, and
  unmount-without-commit rollback discarding dirty changes.
- Append-required writes (`WriteOption::Flush` / unset flag), file size updates,
  `QueryRange` bounds checks, and read-back verification.
- Four-generation save commits (`Commit` and `CommitSaveData`) verifying that
  unchanged save files are hard-linked (`plat_fs_links(...) >= 2`) across backup
  generations, plus `fs_save_copy_slot()` and `fs_save_read_from()` quick-load
  redirection.
- Read-only save mount refusing writes (`FS_R_UNSUPPORTED_OPEN`).
- Directory creation, enumeration, `GetDirectoryEntryCount`, rename, recursive
  clean/delete, debug timestamps, free/total space queries, invalid path
  rejection (`FS_R_INVALID_PATH`), and temporary, cache-storage, and SD card
  mounts.
- Synthetic RomFS delegation through `fs_host.c` (`rom:/hello.txt` read,
  directory listing, unmount, and write refusal with `FS_R_ROMFS_WRITE`).
- Callee-saved register, `sp`, `pc`, `x[30]`, and `tpidr` preservation on `Cpu`
  across real `fs_host.c` host calls.

## Intentional policy boundary (`plat_file_set_readonly`)

Upstream `fs_host.c`'s own internal `probe_fs()` / `probe_save_tx()` calls
`plat_file_set_readonly(ro_dir, 1)` on a directory, whereas
`src/platform/file_posix.c` intentionally enforces `S_ISREG(info.st_mode)` and
rejects directory read-only changes (tested by `fs_mutation_contract`). Rather
than relaxing production `file_posix.c` or patching `refs/pc-recomp/`, the
contract drives the `nn::fs` `HOST_OVERRIDE` APIs directly via `rt_call()` and
explicitly asserts `!plat_file_set_readonly(lab_fs_temp, 1)`.

## Scope exclusions

- Compiled with Clang on Linux only (`simd_fp.h` uses Clang-specific builtins);
  no PS4 SDK linkage or console hardware run.
- Uses a synthetic RomFS fixture and test-only `rt_config` / memory callbacks
  rather than `romfs.c`, `memory.c`, or `loader.c`.
- Does not establish complete runtime linkage, game asset parsing, or game boot.
