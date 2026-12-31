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
  dummy loader symbols, simple `mem_kernel_alloc`/`free`, a `mem_thaw` bridge,
  a `mem_heap_commit` counter, `plat_temp_dir()`, and a minimal synthetic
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

## Watched guest file I/O

`src/experimental/native_fs16.c` binds the counted and exact `ReadFile`
overloads and `WriteFile` to one VM and task epoch. The contract registers
three additional host slots before sealing. Calls through these slots enter
the VM lease, validate guest arguments and invoke the original overrides.
The existing host-buffer cases still use the original slots directly.

- Reads validate the whole destination and the aligned guest count before
  either can change. The pinned loop calls `mem_thaw` before each positional
  read. The test routes that hook to `lab_fs16_thaw`, which prepares watched
  pages for the kernel. A rejected thaw aborts because the hook has no error
  return. A direct RomFS copy gets conservative preparation up front.
- The count stays in a local scalar until the override succeeds. If it overlaps
  the payload, the count wins. EOF and short reads can leave untouched bytes
  on dirty pages. Zero-length requests need no data pointer.
- Writes check the source and optional 32-bit flush flag before any file
  mutation. The flag must be aligned. Readable pages are already committed,
  so `mem_heap_commit` needs no lazy mapping. Writes to disk leave the VM clean.
- Invalid spans and signed file offset overflow return `FS_R_INVALID_ARGUMENT`.
  Keep the binding, file handle and mappings alive through completion. Exclude
  concurrent close and conflicting buffer accesses. These wrappers acquire
  their own lease and cannot run inside another lease on the same epoch.

`tests/runtime_fs16_contract.c` uses a six-page image with writable, read-only,
inaccessible and reserved pages. A coordinator starts draining dirty pages
between thaw and the first kernel read. It must observe both the returned
bytes and the count, with four logical invalidations per dirty native page.
The contract also checks denied spans, EOF, short reads, aliasing, an invalid
flush pointer with unchanged file contents and a round trip from mixed
readable permissions. The test binds one VM during these calls. Concurrent
host-buffer routing, other overloads, real RomFS and guest scheduling remain
open.

Run the hosted contract from the lab root with a clean pinned reference
and a Jaguar-capable Linux host.

```bash
python3 tools/check_host_cpu.py
cmake -S . -B build/fs16 -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DTOTK_PC_SOURCE="$PWD/refs/pc-recomp" \
    -DCMAKE_C_FLAGS="-O2 -g -fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build build/fs16 --target runtime_fs_host_contract
ctest --test-dir build/fs16 -R '^upstream_runtime_fs_host_contract$' --repeat until-fail:20 --output-on-failure
```

## Save recovery across process exits

### Superseded generation cleanup

The hosted regression holds the first commit in `ready-0000000001` by
failing its move-aside rename. During the next commit, it denies deletion
of one file in the older ready directory. The pinned baseline installs the
newer save, then a fresh startup replaces it with the incomplete older
generation. The test checks that transition on disk as a negative control.

The [backport](../patches/fs-host-superseded-save.patch) queues older ready
directories for cleanup before installing the latest one. With deletion
still blocked, two fresh starts read the latest complete pending generation.
After the fault is lifted, two further starts check the installed bytes,
empty transaction directory, and preservation of the prior committed save
in backup. The candidate is built from a copy of the pinned source. The
pin and the combined runtime executable still use the original source.

```bash
cmake --build build/fs16 --target runtime_fs_host_recovery_candidate runtime_fs_host_contract
ctest --test-dir build/fs16 -R '^upstream_runtime_fs_host_superseded_recovery$' --output-on-failure
```

### Publication and backup recovery

`upstream_runtime_fs_host_recovery` seeds two files through guest filesystem
calls, opens the profile in a second process, and exits from the commit worker
at each of five rename boundaries. Each run starts with a fresh temporary
profile. The parent requires a phase-specific exit status before checking the
disk in two new processes.

| Exit point | Required generation at restart |
| --- | --- |
| Before the staging directory becomes ready | Previous |
| After marking the commit ready | Updated |
| After moving the previous save aside | Updated |
| After installing the updated save | Updated |
| After rotating the previous save into backup | Updated |

Each restart checks both files and an empty transaction directory. After roll
forward it also checks that the previous two-file generation survives in a
single backup. These Linux process-exit tests exercise the pinned startup
recovery routine. Console directory sync and power-loss behavior still require
hardware validation.

```bash
ctest --test-dir build/fs16 -R '^upstream_runtime_fs_host_recovery$' --output-on-failure
```

## Returned rename errors

The same CTest case also returns `PLAT_FS_ERROR` from one commit rename at a
time. In every case the pinned Commit call had already reported success to the
guest, and its background thread only logged the failure.

| Failing rename | Generation loaded after restart |
| --- | --- |
| Staging directory to ready | Previous (the new save is lost) |
| Previous save aside | Updated |
| Ready save into place | Updated |
| Previous save into backup | Updated, but the previous save is deleted |
| Every durable rename | Previous (the new save is lost) |

The last row models the current `__ORBIS__` branch of `plat_fs_rename`, which
returns `ENOTSUP` unconditionally. With that adapter, a console build would
accept saves and keep none of them. A verified no-replace directory rename on
PS4 is therefore required before any gameplay with persistence. The injection
runs on Linux; it does not test a PS4 system call.

## Opt-in rename candidate for PS4

`LAB_FS_RENAME_SERIALIZED` replaces `renameat2` with a destination check and
`rename()` under one adapter lock. It is off by default, so the `__ORBIS__`
build still returns `ENOTSUP`. The `upstream_runtime_fs_host_serialized_*`
tests run the same save flow with it, plus refusal and racing-publisher cases.

It is weaker than `RENAME_NOREPLACE`. Only `plat_fs_rename`, `plat_fs_mkdir`,
`plat_fs_link` and `plat_fs_create` take the lock. Anything else that creates a
destination between the check and the rename can have a file or empty
directory replaced. Schema 4 verified ordinary directory rename and
directory sync on console through the isolated probe. The runtime
candidate stays opt-in.

### Decision and console check

On 2026-12-31 the owner accepted this weaker rename for a private PS4 build,
on condition that the console shows ordinary directory rename and directory
sync working. The [schema 4 console record](ANTIGRAVITY-PS4-TEST.md#first-rename-result)
satisfies those probe checks. It also records hard links returning errno 78
and incorrect file metadata sizes. The
[hosted restart fault profile](RUNTIME-DISPATCH.md#integrated-candidate-runtime)
exercises the copy fallback with those conditions and checks the backup.
It also checks recovery from exits immediately before and after the ready
rename with both console faults active, then verifies that a second
restart preserves the same contents.

`totk_lab_rename_probe` gathers it. Build with `scripts/build-rename-probe.sh`
after `python3 tools/lab.py fetch pc-recomp`. It works inside
`/data/totk-ps4-lab/`, removes what it creates and appends each step with its
errno to `rename-probe.log`. `summary usable=1` requires directory rename,
refusal of an existing destination and every directory sync to succeed. Hard
link support is recorded but not required. The probe has no screen output and
does not test power loss. `scripts/package-rename-probe.sh` packages it as
`RPLB00002`. The schema 4 package was tested on console.

## Published renames that report failure

A durable rename returns an error when a parent directory sync fails, although
the entry has already moved. The test does that to every durable rename across
two commits in one session. Both report success to the guest. Restart loads the
first; the second is lost, because upstream does not advance `ready-<n>` after
the first error and the next staging rename finds that name taken. If PS4
rejects directory `fsync` every time, this is what saving would look like.

The candidate [patch](../patches/fs-host-ready-published.patch) checks whether
a failed rename moved `from` to `to` before returning failure so `ready_seq`,
`ready_root`, `swap_in`, and backup logging reflect the actual directory move
(still logging that durability sync failed). `upstream_runtime_fs_host_unsynced_publish`
runs the pinned baseline as a negative control (second commit lost) and the
patched candidate (second commit preserved across two restarts with an empty
`save-tx/` directory). The pinned reference and combined runtime executable
remain unchanged.

## Handle close race

In the pinned `close_file`, validating a handle and freeing its slot take the
lock separately. Two threads closing one handle can both pass; the second
then closes a null file and reports nothing. If another open reused the slot
in between, it could close that new file instead (by inspection, not tested).
`patches/fs-host-handle-close.patch` backports upstream `e5b315a5` so both
happen under one lock. `upstream_runtime_fs_host_close_race` forces the
interleaving: the pinned build accepts both closes and the candidate stops on
the second. Upstream's matching `romfs.c` change is not built or tested here.
A guest that closes a handle after its slot was reused is still not caught.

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

## Combined save candidate

`patches/fs-host-save-combined.patch` applies the superseded-save,
single-lock close and published-rename candidates together. The first two
apply cleanly in sequence. The third conflicts in `swap_in` with the first,
so that one line was merged by hand. The combined source is built twice,
with the default rename and with `LAB_FS_RENAME_SERIALIZED`.

Both builds run the interruption and rename-failure matrix, the superseded
and published-rename cases against the pinned negative controls, and the
double-close race.

The candidate also changes one upstream behaviour: a replaced save that
cannot be moved to `save-backup` stays in `save-tx/old` instead of being
deleted. While that rename keeps failing, later commits wait in
`ready-<n>`, the game loads the newest one, and `save/` stays one commit
behind. A test keeps the rename failing over two commits and three
restarts, then clears it and finds all three generations. The pinned build
keeps no previous save in the same run.

A second test combines blocked older-generation cleanup with renames that
succeed and report failure. Other fault pairs are untested.

```bash
cmake --build build/dispatch --target runtime_fs_host_contract runtime_fs_host_combined_candidate runtime_fs_host_combined_serialized_candidate
ctest --test-dir build/dispatch -R '^upstream_runtime_fs_host_combined' --output-on-failure
```
