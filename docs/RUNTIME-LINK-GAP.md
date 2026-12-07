# Real runtime object compilation and link gap

The hosted adapter audit now compiles a deliberately selected set of **unmodified
pinned runtime source units**, not substitute functions that return fabricated
success. The source lock is checked before compilation. Logs and undefined-symbol
inventories are retained in private Actions artifacts. No source is copied into
the laboratory or modified under `refs/`, and no generated game layout or RomFS
configuration is invented.

At pinned reference `a08476d1d70f9b88148bf60b630d14201d849fcb`, these units compile
as host objects: `kernel.c`, `ipc.c`, `fs_host.c`, `dispatch.c`, `hostfn.c`.
The object audit uses the conservative x86-64-v2 baseline and pinned ISA checker;
the executable contract lanes separately use Jaguar flags. Jaguar allows AVX,
whereas this conservative audit deliberately does not.
Three units stop at real generated-header boundaries: `memory.c` and `loader.c`
need `layout.h`; `romfs.c` needs `romfs_config.h`. The gate now enforces these exact
outcomes so a new unrelated compiler failure cannot be mislabeled a known blocker.
Changes to the selected pinned source or deliberate game-free fixture design
require explicit review of the gate, not silent synthetic headers.

A relocatable link combines the five successful objects, resolves actual internal
references and inventories what is still missing. A second relocatable link adds
all original adapter objects, detecting duplicate definitions and verifying that
the unresolved platform set matches the individual-object inventory. This is not
an executable link: libc, pthreads and services supplied by other runtime units
remain undefined. Nothing from this audit is run or packaged.

## Important observed gaps

- Kernel objects still need asynchronous interruption,
  module address information and guest-memory commit. These are not covered by
  the laboratory I/O worker. The fiber functions and the scheduling set (yield,
  thread identity, priority as a hint, CPU time as unknown, process id, usable CPUs) now have host-tested
  adapters and show as adapter-satisfied in the combined link; see
  [scheduler and fiber contract](SCHEDULER-CONTRACT.md).
- IPC still requires pointer-readable queries and self-process probe launching.
- Host filesystem runtime code includes writable/save transaction operations,
  directory operations, error reporting, time and disk-space services. The eight
  read-only file APIs do not make that runtime filesystem complete.
- Dispatch needs allocation, protection and commit statistics. Checked-copy guest
  memory does not supply the runtime's direct-address allocation contract.
- Host-function registration still depends on loader and kernel services even
  though it has no direct external platform imports in the selected object.

`other_unresolved` includes both legitimate libc imports and runtime cross-unit
dependencies; it is not a list of APIs to stub. Weak linker-section references are
reported separately. Optimizer inlining/dead-code elimination can change object
imports; this inventory is configuration-specific, not a source reachability proof.

The original Linux backend is deliberately not linked alongside the adapters.
Neither is upstream `platform/common.c`, whose events/once/recursive locks would
duplicate the laboratory implementations. Full boot requires a coherent backend
selection, not progressively mixing duplicate platform implementations.

## Scope exclusions

No runtime object in this audit is SDK-compiled, no game code or data is linked,
and no generated headers are produced. This supplies a regression-tested view of
the actual integration gap, not evidence that a game-runtime executable exists.
Vulkan/audio/input dependencies, complete renderer linkage, scheduling semantics,
memory budgets and the licensed upstream dependency graph remain separate work.

## Clock and temp-dir adapter (3 more definitions)

`src/platform/clock_posix.c` defines `plat_unix_time_ns`, `plat_gmtime` and `plat_temp_dir`, checked by
`tests/clock_contract.c`. The temp directory is `$TMPDIR` or `/tmp` on a host; a console build uses
`TOTK_LAB_TEMP_DIR`, whose value is unverified until the kit's writable path is known. Local time zones
(`plat_localtime`), executable and module queries and `plat_commit_info` are still not defined.

## File-system adapter (20 more definitions)

`src/platform/fs_posix.c` defines the sixteen `plat_fs_*` functions plus `plat_file_pwrite`,
`plat_file_set_size`, `plat_file_fsync`, `plat_file_set_readonly` and `plat_file_write`
(`tests/fs_contract.c`, in a private temp directory). Notes:
- Symbolic links and special files are reported as `PLAT_FS_LINK` and never followed or opened;
  `plat_fs_rmdir` removes a link to a directory but not the directory.
- `plat_fs_rename` never replaces. It uses `renameat2(RENAME_NOREPLACE)` on a Linux host; elsewhere (and in
  a kit build) it is check-then-rename, which is racy against other processes.
- Unverified on the console: statvfs, hard links, fsync on the save mount, and the real path layout.
  A failure is reported as `PLAT_FS_ERROR` or 0, never faked. `plat_fs_busy_reason` is always empty
  (only Windows needs it). Baseline: 92 of 165 external functions defined.

## Process and loader adapter (5 more definitions)

`src/platform/proc_posix.c` defines `plat_exe_path`, `plat_exe_base`, `plat_module_of`, `plat_run_self` and
`plat_commit_info` (`tests/proc_contract.c`; the test binary runs itself as the child). Host build: `/proc`,
`dladdr`, `posix_spawn`; the child environment is a private copy, so no `setenv` races. Kit build
(`TOTK_LAB_PS4`): the console has no `/proc`, no queryable loader and no child processes, so these return
0, -1 or "unknown" rather than guess; `plat_exe_base() == 0` makes the runtime's offsets absolute addresses.
Whether the runtime's probes and crash reports are useful in that mode is unverified.

## Interruption adapter (4 more definitions)

`src/platform/intr_posix.c` defines `plat_intr_self/free/stop/resume`. Host (Linux x86-64): a real-time
signal (`SIGRTMIN+4`) whose handler records `rip`/`rsp`, parks the thread on a futex and, on resume, may
rewrite the saved `rip`. A stop that does not complete in 200 us withdraws its request, so a late signal does
nothing. Handles are recycled, never unmapped, because a late signal may still read one. Console build:
`plat_intr_self` returns NULL, nothing is faked (I6 unanswered). The handler does not yet coexist with a
fault-based write watch or the kit's crash handlers (R5). The test cannot run under TSan (it ends a thread
with a raw exit syscall).

State after this step: the real-runtime object audit has **no** missing platform functions; 101 of 165
external functions are defined. That means the audited objects link on the host, not that the runtime works.
