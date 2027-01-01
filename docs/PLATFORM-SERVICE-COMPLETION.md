# Platform service completion work

The lab is not a bootable game port. Completing a subset must not be presented as
completion of the full platform, consumer integration, or executable link.

## M2 build checks

The hosted Clang 19 audit at the locked PC source
`a08476d1d70f9b88148bf60b630d14201d849fcb` found 121 unique adapter
definitions out of 165 external platform declarations. This includes
explicit desktop rejection paths. The 22 adapter objects and five selected
runtime objects passed the x86-64-v2 instruction check. A separate hosted
Jaguar build passed the focused instruction screen in `check_m2_build.py`.

The eight-unit audit compiled five files. Its 11 unresolved platform calls
are five fiber operations, four interruption operations, memory commit and
readability. The full census compiled 56 of 120 files. The first errors for
the others were 49 third-party headers, nine generated headers and six
Windows headers. It found 29 distinct strong platform gaps, all assigned
to other milestones. The `import_index` in `runtime-census.json` distinguishes
strong definitions, weak fallbacks, consumer lists, system functions and
remaining runtime dependencies. All 1,043 indexed names had a group.
There were no duplicate strong runtime definitions in that subset. Only
weak fallbacks were visible for 106 imports. These need explicit review
as additional objects enter the link.
A peer definition is a candidate until the final link selects it.

The native runner now queries the PS4 module list and the calling thread's
affinity using the ABI in pinned kit `e06a015`. It accepts the package path
only when its own code belongs to `eboot.bin`. It counts the set bits in the
returned mask and never changes thread affinity. Entropy
uses the kit's linked `getentropy` in chunks of at most 256 bytes.
Hosted fixtures test invalid masks, segment gaps, oversized inventories,
stale handles, truncated names and entropy failure. The actual ABI still
needs the [native diagnostic](ANTIGRAVITY-PS4-TEST.md#diagnostic-journals).

### Local evidence

* Both readiness and graphics builds emit `m2-checks.json`. The readiness
  build checks the adapter archive against the exact API baseline, screens
  its disassembly for incompatible instruction families and checks selected
  linked service and kit symbols. This screen does not decode every ISA
  extension or cover every third-party object.
* Both builds cross-check the reported dynamic imports with the executable.
  Set `TOTK_LAB_IMPORT_BASELINE` to a separate previously reviewed
  `ps4-build-report.json` with the same target set. Names, bindings and
  multiplicities must match exactly. Without one, the report says
  `unreviewed`. Investigate drift before adopting any new baseline.
* Use the [graphics inventory](ANTIGRAVITY-PS4-TEST.md) for the Vulkan probes.
  For a separate runtime inventory, pass `--runtime-deps /absolute/path/inputs.json`
  to both capture and verify in `tools/toolchain_manifest.py`. The JSON object
  maps each dependency to a list of absolute header and archive paths.
  Include all effective headers and archives. The minimum filenames are
  `vma` → `vk_mem_alloc.h`, `opus` → `opus.h` and `libopus.a`,
  `vpx` → `vpx_decoder.h` and `libvpx.a`, and `zstd` → `zstd.h` and
  `libzstd.a`. The manifest hashes the selection, file contents and thin
  archive members. Review it against the actual compiler and linker commands.
  The diagnostic packages do not need these runtime libraries.

### Open acceptance criteria

The main runtime unit stops at `layout.h` before its `plat_crash_hook`
consumer appears in the object census. A compatible crash callback still
needs fault context and correct ordering with the native write-fault router.
Keep the kit's existing handler in place. The console rename probe tested
serialized writers only. A process-local mutex cannot protect against an
independent creator. The default adapter returns an unsupported error when
no atomic primitive is available. Backup restoration and the new services
need console evidence. A successful reopen alone cannot establish durability
after interruption. Actual selected dependency hashes, import review and
the final PS4 runtime link remain outstanding.

## Historical service inventories

### Earlier M2 service inventory

The Clang 19 Linux census at the pinned PC revision
`a08476d1d70f9b88148bf60b630d14201d849fcb` compiled 56 of 120 runtime C
files. First errors in the other 64 were 9 missing generated headers,
49 missing third-party headers and 6 Windows headers. Header availability
can change these numbers. Do not fabricate the missing generated files.

`plat_temp_dir`, which `fs_host.c` imports, is also defined in `temp_posix.c`. Linux uses
`TMPDIR` or `/tmp`. PS4 creates `/data/totk-ps4-lab/tmp`; that branch is tested
on Linux with a local root and has not run on a console.

The portable adapter defines 99 of 165 external functions (adding
`plat_process_uptime_ns`, `plat_random`, `plat_ui_language`,
`plat_user_locale`, and `plat_stderr_path` in `process_posix.c`; non-Linux
targets including `__ORBIS__` explicitly return `0` / `""` for Linux-backed
queries until verified console equivalents exist). At the 93/165 census run,
compiled objects imported 46 distinct missing platform functions and 26 gaps
had no observed strong consumer. Reassess them after the next hosted census
run and as more units compile.
The narrower eight-unit audit sees 16 distinct gaps across five compiled units.

| Consumer in the narrow audit | Remaining work |
| --- | --- |
| `kernel.c` | CPU availability, executable base and module lookup, five fiber functions, four interruption functions and main-stack commit |
| `ipc.c` | Safe guest readability query and a decision on the self-test subprocess |
| `fs_host.c` | Safe guest readability query |
| `dispatch.c`, `hostfn.c` | No missing platform symbols in the object audit. Other runtime dependencies remain. |
| `memory.c`, `loader.c`, `romfs.c` | Build blocked by private layout or RomFS configuration |

A Linux-only [readability query](../src/experimental/readable_linux.c) now has
its own contract (`hosted_readable_contract`): guard pages, partial reads and
ranges that wrap past the top of the address space, which the pinned Linux
`plat_mem_readable` accepts. It is not wired into the runtime fixtures, is not
counted in adapter coverage and says nothing about Orbis, where `ipc.c` and
`fs_host.c` still lack this query.

The [hosted kernel test](RUNTIME-DISPATCH.md#hosted-kernel) now uses Linux
affinity queries, executable paths and loader information. The Linux-only
implementation stays out of the portable baseline. On console, establish
available cores and use a verified module inventory before enabling any
address-based diagnostics or scheduler decisions.

## Desktop integrations left out

[`desktop_unsupported.c`](../src/platform/desktop_unsupported.c) defines the
vendor-library, Discord socket, shell, self-test subprocess and launcher calls
so each returns the failure `platform.h` documents (`restart_wait` reports
nothing to wait for). This decides the `ipc.c` self-test subprocess: it cannot
start, so `--probe-ipc` stops with its own named error. Coverage is 116 of 165.
These definitions add no capability and are not console evidence. Child
processes (shader worker replacement, M7), `plat_reexec`, fonts, screen size and
measurement calls stay unresolved.

## Census at `e01acb3`

Of 120 pinned `runtime/*.c` units, 52 compiled on the host; 52 stopped at a
third-party header, 9 at a generated header, 6 at a Windows header and 1 at
another compile error. 49 external platform functions lack a definition, 33 of
them imported by a compiled unit. All 49 have a group.

| Group | Imported, undefined | Consumers |
| --- | --- | --- |
| M2 identity | `cpu_usable`, `exe_base`, `module_of`, `exe_path` | `kernel.c`; `exe_path` also configuration, mods, cheats, shader and overlay units |
| M3 guest memory | `mem_commit`, `mem_decommit`, `mem_reserve`, `mem_state`, `mem_readable` | `kernel.c`, `plugin_init.c`, `ipc.c`, `fs_host.c`, mods and probes |
| M4 scheduling | five fiber calls, `thread_priority` | `kernel.c`; priority in audio, shader and playtime units |
| M4 preemption | four interruption calls | `kernel.c` |
| M6 presentation | `screen_size` | `cfg.c` |
| M7 shader worker | four child-process calls | `gfx_shader.c` |
| M11 measurement | `cpu_load`, `gpu_load`, `load_open`, `load_close`, `mem_info`, `process_memory` | `perfmon.c`, `perf.c` |
| M12 tuning | `cpu_cores`, `process_affinity`, `thread_perf_core` | `perf.c` |

Names omit the `plat_` prefix. Units that failed to compile can hide further
consumers, so the other 16 are not shown to be unused. Linux experimental
versions of some calls exist for hosted fixtures; they are not portable
adapters and are not counted here.

### Reading the CI report

Download the `adapter-object-audit` artifact from the
[bring-up workflow](../.github/workflows/bringup.yml). Its
`runtime-census.json` includes a `platform_services` section with one row per
missing API, sorted consumers, separate weak references and counts by
[work group](../ci/runtime-service-groups.json). Review `unclassified` after
dependency or source changes. A consumer list only identifies strong object
imports. Desktop exclusions are proposed build choices and still require
proof that no selected unit retains the import. Check `other_unresolved`
per unit for non-platform link dependencies.

`platform_coverage.py` also rejects multiple text or weak providers of the
same platform API across the supplied objects. This catches accidental
double selection before linking. Final archive member selection and console
link maps still require separate review.

## Wall clock and file/directory mutations

Original `clock_posix.c` supplies realtime nanoseconds, UTC/local conversions and
current local time. Overflow, malformed timespec and syscall failures return
failure rather than wrapping. Local time uses the OS-provided timezone; console
timezone configuration remains unverified. No writable console temp path is guessed.

File handles now support positional writes, fsync, resize, exclusive create and
read/write open. The descriptor layout lives in one private header. Short writes
are returned to the caller, not hidden. Mutating file opens reject a final symlink
and nonregular files rather than following an uncontrolled destination. This is
a stricter candidate policy, not a filesystem sandbox or defense against hostile
parent-directory replacement. Failure after exclusive creation can leave an empty
file; callers must reconcile their transaction state.

Directory services add mkdir, unlink, rmdir, hard links and directory fsync.
Removing a symlink to a directory removes the link, not the target. No-replace
rename uses Linux renameat2 without a check-then-replace fallback. The console
implementation returns ENOTSUP until an atomic native primitive is verified;
therefore save transactions are **not console-complete**. A durability failure
after rename reports failure even if the namespace change already occurred.
On Linux, durable rename attempts both parent directory syncs after publication
and preserves the first failure. The failure contract injects destination-only,
source-only and dual failures across separate directories, checking both sync
attempts and the resulting filesystem state. Inspect the namespace before any
retry.

`plat_fs_os_error` is preserved across successful calls. Positional write/fsync
use their API's failure return and errno, not a promise to update fs error state.
Concurrent close/resize/rename lifetime coordination remains the caller's job.

Four hosted contracts cover wall-clock conversion/failure boundaries and file
mutation/durability failures. All use synthetic temporary data only. SDK clock
EBOOT/segment and full adapter archive builds passed; none ran on a console.

## Remaining blockers to requested steps 1–3

1. Platform completeness: atomic console no-replace rename, whole-file durable
   replacement, remaining process/module/affinity services and explicit optional
   feature selection. Experimental fibers/interruption are not promoted merely
   because an archive links.
2. Native consumer integration: real loader/memory/IO/renderer consumers still
   require explicit guest/native semantics. The pinned reference stays read-only.
   Standalone helper tests do not close this gate.
3. Full runtime executable: missing generated `layout.h`/`romfs_config.h`, selected
   external libraries and unvalidated graphics archive inputs still prevent an
   honest complete link. No fabricated generated files or success stubs are used.

Hardware correctness remains a separate step; successful SDK builds do not prove it.

## Verification checkpoint

At `3da64e2`, all nine triggered workflows passed, including the new four-service
contract suite at O0/O2/O3 with ASan/UBSan and twenty repetitions (240 executions):
https://github.com/the-drk/totk-ps4-lab/actions/runs/49150020453 .
Broader bring-up, including production symbol inventory and selected runtime
partial links, also passed:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49150020654 .

## Reusable native dispatch consumer

`native_dispatch16` now owns an offset table backed by native VM and reader epochs.
Unlike the earlier test-local transaction, this is a reusable API: validated
expected-value batches, duplicate/out-of-range rejection, cross-page patching,
all-pages-open-before-write and reseal-before-publication. Failed opens roll back
already-opened permissions with slot values unchanged. Failed reseals abort while
admission remains closed; returning to readers with writable dispatch data is not
allowed. Fault injection checks this policy. Allocation/validation is task-cold;
the simple duplicate check is quadratic in batch count and is not a hot-path API.

The API stores uint32 offsets, but the caller still owns guest-address validation,
anchor/executable lifetime and complete-call lease boundaries. It is not silently
injected into pinned `rt_dispatch_reroute`: existing runtime tasks must first adopt
the lifetime contract. SDK EBOOT/segment builds passed for this reusable consumer.

## Execution blocker after the checkpoint

At `44f070b`, GitHub rejected all triggered hosted jobs before execution because
recent account payments failed or the spending limit needs increasing. Example:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49150637463 .
This is infrastructure rejection, not a failed contract and not a passing test.
The newer native dispatch batch/failure contracts are compile/SDK-verified only.
The local CPU lacks the required Jaguar AVX capability; flags are not weakened
to obtain a misleading local execution result. No alternate capable runner or
emulator is installed. Account billing is not changed by this work.

Follow-up file work adds whole-file writes (short-write/EINTR/zero-progress/error
controls) and descriptor-based read-only permission changes. Whole-file writes
are deliberately not atomic or durable; failed writes may leave a partial file.
They reject final symlinks and validate regular-file type before truncation.
Permission changes preserve ordinary permission bits but strip special mode bits;
they require read access to open the inode. These are explicit candidate policies,
not unrestricted compatibility claims.

The latest successful `3da64e2` selected-object audit still lists platform imports
for CPU availability, module discovery, self-process probing, memory readability,
temp path and runtime memory commit, plus experimental fiber/interruption exports
not selected in production. The latest follow-up removes file write/read-only
imports but does not resolve those architectural gaps. Census still observes
55/120 standalone compiled units and the three generated-header-gated units.
No full executable link or runtime consumer integration is claimed.

## Follow-up: process identity and native data-image assembly

Original process services now implement actual process ID, immediate exit,
validated environment set/remove and bounded process CPU-time conversion.
Environment mutation is initialization-only: no claim of safe concurrent getenv
or mutation. CPU time returns zero when unavailable. Hosted synthetic contracts
are configured; local hosted/SDK compilation, process EBOOT/segment and production
archive builds passed. Execution remains blocked as described above.

SDK inspection found a `dladdr` header declaration, but the external kit's reviewed
linker script explicitly states that proper POSIX dladdr is unavailable on PS4.
It would be misleading to add a Linux implementation plus console unknown stubs
and count module discovery as complete. Similarly, SDK affinity declarations do
not establish the process-usable CPU contract. Neither is guessed here.

`native_image16` connects the strict layout planner to actual VM allocation,
commit, data copying, zero fill and final permission sealing. It validates all
segment ownership before reserving; failed private construction is discarded.
Its contract checks copied data/zero fill, writable data, incompatible ownership
rejection and collision refusal preserving the existing mapping. SDK EBOOT and
segment checks passed. This is a reusable original **data-image** consumer, not
NSO parsing, relocation, executable code generation, a guest memory SVC layer or
integration into pinned loader.c. No source content or layout is invented.

These additions do not close requested steps 1–3. The true loader needs generated
layout identities; the real guest memory layer's 4 KiB permissions and 64 GiB
alias reservation cannot safely be replaced by this strict native-page API.
Changing those semantics requires an explicit consumer fork/design and validated
layout/hardware constraints, not simply linking additional experimental objects.

Local follow-up audit compiled every production adapter with Clang 18, checked
the required baseline, compiled the five selected real runtime units and passed
both relocatable partial links plus the conservative ISA check. Result: **79 of
165 active-header external APIs defined, 86 missing** (symbol coverage only).
Sixteen platform imports remain in the selected partial link: CPU availability,
executable base, five fiber functions, four interruption functions, memory commit,
readability, module discovery, self-process probing and temp directory. This
confirms that the newly added process ID and file services resolve real imports,
but also demonstrates why a complete runtime executable cannot yet be claimed.
Output: `/root/totk-ps4-lab-build/process-image-runtime-audit` and
`/root/totk-ps4-lab-build/process-image-adapters/coverage.json`. The selected audit
records its conservative x86-64-v2 flags; SDK/contract builds keep Jaguar flags.

## Path and append services checkpoint

Follow-up portable services add `plat_getenv` in `process_posix.c` (with
null/empty/buffer-fit checks) and `plat_tz_west` in `clock_posix.c` (computing
the standard UTC offset via `tzset`, `localtime_r` and `gmtime_r` across
January/July non-DST probes without relying on glibc `timezone` or non-POSIX
`tm_gmtoff`), raising adapter coverage to **93/165** external APIs (72 absent).
The sixteen missing platform imports in the five-unit runtime partial link are
unchanged because none of those sixteen are portable without kit/hardware
verification. `process_service_contract` and `clock_conversion_contract` verify
the new contracts locally; hosted Actions and SDK archive re-verification are
pending.

Earlier `91/165` mapping checkpoint (`2cd9706`): `plat_file_map` supplies native
read-only process-lifetime views, not guest mappings or snapshots. At `2cd9706`,
live mapped readers plus atomic replacement passed thirteen contracts × twenty ×
O0/O2/O3 ASan/UBSan (780 executions), service run `49244001743`; all nine
workflows passed. See `FILE-MAPPING.md`. This does not change the sixteen
selected missing imports or close the full executable link.

`plat_file_replace` now syncs a regular source, pins both parents, performs
replace-rename, and attempts both parent barriers. `c025db8` passed eleven service
contracts × 20 × O0/O2/O3 ASan/UBSan (660 executions), run `49240494321`, including
expanded getcwd/mkdir failure and EEXIST creation-race controls. Coverage is now
90/165 external APIs defined, 75 absent. The selected partial link still has 16
missing platform imports; no full link or console execution is claimed.
All nine workflows at `1715215` also passed, including bring-up/census and core
regressions. Follow-up cross-parent/destination-symlink controls are separate.

Original `path_posix.c` implements lexical absolute paths, descriptor-relative
recursive directory creation, suffix-filtered regular-file listing and unlink
deletion. Original `append_posix.c` supplies unbuffered process-lifetime append
handles and serialized complete writes through each shared handle. See
`PATH-SERVICES.md` and `APPEND-SERVICES.md` for lifetime and failure limits.

At `3da7127`, all nine triggered workflows passed, including full bring-up/census,
core sanitizer/TSan, dispatcher and I/O stress. The nine-service matrix passed
540 ASan/UBSan executions. At `1715215`, the expanded eleven-service matrix passed
660 executions, including 24,000 concurrent 4 KiB append records across repetitions.
SDK archive, static analysis, 61 tooling tests, path/diff guards and local partial
links/ISA checks passed. Symbol coverage is now 89/165 external APIs defined,
76 absent; 16 imports still remain in the selected runtime slice. These services
do not solve native guest-memory integration or generated-input link blockers.

## Atomic file publication checkpoint (earlier)

`plat_file_write_atomic` now has an original descriptor-anchored implementation,
explicit pre/post-rename failure semantics, concurrent reader contracts and
process-exit controls. See `ATOMIC-FILE-WRITES.md`. At `6f07ce4`, all seven service
contracts passed 20 repetitions at O0/O2/O3 ASan/UBSan (420 executions), run
`49236704928`; clean pinned inputs/build options/binary identities are retained.
SDK archive compilation, static analysis, 61 tooling tests and partial-link/ISA
checks passed locally. Coverage is 83/165 external APIs defined, 82 absent;
the selected runtime partial link still has the same 16 missing imports.

The simultaneous-writer follow-up at `1c81378` passed all seven service contracts
again (420 ASan/UBSan executions), run `49237128655`. The broader bring-up run
`49236910307` passed CPU flags/atomic/SIMD, platform sanitizer execution and thread
TSan. Its adapter job passed compilation, ISA rejection control, symbol inventory,
partial links and reference-tampering controls, but the census step was marked
failed with `The operation was canceled` after writing its report. Do not count
that workflow as fully passed or assume the cancellation cause. Retained census
still reports 55 compiled / 9 generated-header / 49 third-party-header /
6 Windows-header / 1 other compiler failure, matching the prior known blockers.
Local retained artifacts: `atomic-services-49236704928` and
`atomic-bringup-49236910307` under the approved OpenCode temporary directory.

## Public hosted verification restored (earlier checkpoint)

At the owner's explicit request the repository was made public after a bounded
review of 666 reachable historical blobs across 212 paths found no restricted
paths, binary payloads or common credential patterns. This is not a comprehensive
secrets or legal audit. Ignored game inputs, external references and SDK files
were not added. Standard public hosted runners now execute successfully.

Exact revision `f114d02` passed the 17-contract core O0/O2/O3 ASan/UBSan matrix,
20 repetitions per contract (1,020 executions), including the previously unrun
image/dispatch failure controls. The five service contracts passed the same
matrix/repetition setup (300 executions). Native consumer static analysis passed.
Evidence: core run `49157776003`, services `49157775925`, analysis `49157775802`.
These supersede the earlier billing-blocked execution status for that revision.
They do not establish console correctness or full-runtime integration.

Follow-up implements `plat_file_sync` (fflush before fsync), `plat_file_flush`
and `plat_file_truncate`. Path operations pin a regular inode, refuse final
symlinks/non-regular objects, retry EINTR and report close failures. Truncation
does not create absent files and rejects unrepresentable lengths. These are
file-data barriers, not claims of directory/namespace crash durability.
Contracts cover extension zero fill, stream writes, missing paths, symlinks,
directories, overflow and fsync error/retry. Local hosted compilation, SDK
production archive and 57 tooling tests passed. No standalone mutation EBOOT
target exists; no EBOOT execution is claimed. Symbol audit: 82/165 external
APIs defined, 83 absent; the selected partial link still has 16 missing imports.

Hosted follow-up at `65322ba` passed all five service contracts, 20 repetitions
at O0/O2/O3 with ASan/UBSan (300 executions), including the new flush/sync/
truncate checks and fsync failure/retry controls: run `49158084156`.

## Native consumer failure-control follow-up (historical compile-only checkpoint)

Added VM-boundary image-construction fault injection for reservation failure,
each of the two commits and each final permission seal. It checks exact cleanup
counts and uses Linux mincore to verify that all pages of the discarded mapping
are absent, including a reserved middle hole. Invalid ownership must cause zero
reservation calls. A successful construction/free is the cleanup control.
This contract compiles with Jaguar flags and is configured as the seventeenth
core contract; it has **not executed** while capable hosted execution is blocked.
It does not yet inject allocator failures or failed cleanup/unmap.

Local Clang 18 static analysis of both native image and dispatch implementations
passed with warnings/errors enforced. A dedicated workflow preserves the same
analysis setup. Static analysis is useful independent evidence, not a substitute
for sanitizer execution, fault behavior, complete runtime integration or console
validation. The 57 Python tooling tests and path/diff checks also passed.

The Linux readability contract rejects oversized and wrapping copy requests
before calling the kernel. If the host returns ENOSYS for a one-byte self-read,
CTest records a skip after checking that the adapter fails closed. GitHub CI
still requires the real mapping and protection checks to pass.
