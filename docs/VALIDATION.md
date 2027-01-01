# Hosted and local validation record

Date: 2026-12-06. No console tests performed.

## Diagnostic package journal readiness (2026-12-13)

### Exact legacy reference recovery

Hosted follow-up at `d5f8684`: all four triggered workflows passed, including the
new strict-page dispatcher tests:
- https://github.com/the-drk/totk-ps4-lab/actions/runs/49113446460 (bring-up)
- https://github.com/the-drk/totk-ps4-lab/actions/runs/49113446458 (repository)
- https://github.com/the-drk/totk-ps4-lab/actions/runs/49113446532 (filesystem)
- https://github.com/the-drk/totk-ps4-lab/actions/runs/49113446467 (I/O stress)

The local SIGILL investigation identified an actual host/target ISA mismatch:
WSL advertises AMD A4-3330MX without AVX. `strace -k` plus disassembly locates
the platform test's fault at `plat_fp_get` / `vstmxcsr` (`0x117a46`) and the
allocation test's fault at `main` / `vxorps` (`0x118c27`) in the retained
`native-page-contract` build. Both are AVX instructions permitted by `btver2`.
This explains these two failures, not individually every historical SIGILL.
No SDK/compiler flags or reference sources were changed to hide the mismatch.
`tools/check_host_cpu.py` and `scripts/test-hosted.sh` now reject an incapable
execution host before starting the full Jaguar suite; cross-compilation remains
allowed. Passing isolated binaries locally is not a full-target ISA validation.
Four original preflight tests cover capable/missing/heterogeneous/unknown CPUs.

Follow-up: the matching Vulkan-Headers 1.4.357 audit and a fresh hardened-tool
rerun both compiled all 14 selected real PS4 units. See `PLATFORM-REUSE.md` for
the retained report identity and limits. Repository checks and all six bring-up
jobs passed at `ab150bb`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49112464781 and
https://github.com/the-drk/totk-ps4-lab/actions/runs/49112464811 .

The subsequent hosted 16 KiB dispatcher model passed all three runtime modes
under Clang 21 ASan/UBSan, alongside the three existing normal-page modes,
10 repetitions each (60 invocations). Every invocation includes 80,000 concurrent
dispatches and a million-call tail chain. The 16 KiB cases explicitly verify that
the incompatible 4 KiB reroute is rejected without slot mutation. This does not
establish console VM correctness or resolve production rerouting. Logs remain in
`/root/totk-ps4-lab-build/native-page-contract/Testing/Temporary/LastTest.log`.

Broader local Clang 21 ASan/UBSan follow-up: all targets built, but only **34/43**
CTest cases passed. Nine cases failed with SIGILL or missing expected diagnostics
because of SIGILL (allocation, dispatcher negative controls, three hostfn modes,
hostfn negative controls, diagnostic, CPU platform and time platform). The six
normal/native-page dispatcher cases passed again. This resembles earlier local
illegal-instruction failures but the cause is not established; GDB is absent and
no debugger was installed. Do not treat the latest whole local suite as green.
Hosted results at `ab150bb` precede these new changes and are not their validation.

The previously unavailable base commit was recovered from a public backup;
`tools/recover_legacy.py` verified exact-base patch application in fresh hosted
checkouts. Both optimization/sanitizer lanes passed at `71f5d95`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49110226767 .
They run original upstream synthetic tiling, ASTC and GPU-selection tests, not game
code. Downloaded `-O2` evidence confirms 3,000 tiling cases with zero failures and
280,000 random ASTC blocks with all checks passing. Repository checks also passed:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49110226731 .
The validated PC-runtime track remains unchanged. No legacy runtime merge, full
legacy SDK build, console test or performance improvement is claimed. See
`LEGACY-RECOVERY.md` for exact identities, missing dependencies and reuse limits.

### Fresh existing-tool SDK readiness follow-up

The current probe and eleven-suite diagnostic freshly linked and converted to
EBOOT under WSL with Clang 21.1.8, the existing OpenOrbis linker and unchanged kit
HEAD `e06a0151b4cf139b4184152061d57d43a1476cd9`. Both kit OELF segment checks passed.
The complete `ps4_adapter_compile` archive also cross-built. A 16-bit OpenOrbis
`nlink_t` exposed a `-Werror` tautological comparison in the filesystem backend;
explicit widening now preserves overflow checking on both SDK and Linux targets.

A private selected-input manifest fingerprints 5,924 files, including effective
compiler/tool bytes, SDK headers/libraries, selected sysroot inputs, packaging
executables and kit runtime/toolchain sources. Pre/post build verification passed
with SHA-256 `6fd8f3efd58c6b60da6d137286f5e724ec90726dec432b8fd72d156dd597034c`.
The same six existing kit modifications were preserved. This is drift detection,
not hermetic pinning: host shared libraries, compiler resource headers, environment
and packaging runtime dependencies are excluded. No SDK installation occurred.

Selected checks passed for 57 original-source compile commands (Jaguar flags,
no AVX2/FMA) and both linked executables (stdio wrappers, memory guards, allocator,
thread creation and shell-managed exit). Undefined symbol inventories were saved;
no unresolved `lab_`, `plat_`, `__wrap_` or `__real_` symbols were found. System
imports and optional kit hooks remain; this is not full import ABI validation.

Private evidence: `/root/totk-ps4-lab-build/readiness-20261213/`, including
`ps4-build-report.json`, `readiness-checks.json`, `provenance.json` and the copied
toolchain manifest. Probe EBOOT: 901,504 bytes, SHA-256
`ab2fe1233c6576d04632f86e165fd38270ac2086aede1b050dbc04905894a313`.
Diagnostic EBOOT: 951,648 bytes, SHA-256
`55a5d2a323f6b1bd1613555931f85cde309c079599f8fca7b653c38165a258be`.
No binaries were uploaded. All 32 Python tooling tests, tracked-path guard and
readiness script syntax check passed locally. A fresh SDK cross-build was local
because hosted SDK provisioning remains unconfigured; no local sanitizer/stress
execution or console execution was performed in this follow-up.

The identity and screen specification is only a proposal in
`PACKAGE-IDENTITY-PROPOSAL.md`. No display implementation, package identity approval,
PKG creation or console validation is claimed. These remain explicit gates.

Implementation revision `82b7be1` also passed hosted repository checks,
filesystem optimization/sanitizer lanes, all six bring-up jobs and I/O stress:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49109402851 ,
https://github.com/the-drk/totk-ps4-lab/actions/runs/49109402879 ,
https://github.com/the-drk/totk-ps4-lab/actions/runs/49109402869 and
https://github.com/the-drk/totk-ps4-lab/actions/runs/49109402854 .
The committed readiness script was rerun successfully at that revision, with
selected toolchain verification before and after and no rebuild necessary.

Final implementation revision `5278669` passed all six journal sanitizer jobs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49097743572 .
Clang and GCC each exercised `-O0`, `-O2` and `-O3` with ASan/UBSan, repeating
the contract 25 times per lane (150 successful executions). Downloaded artifacts
from all six lanes contain the expected passing JUnit case; hosted logs confirm
25 repetitions in each lane. The Clang `-O3` JUnit output was inspected directly.

The extracted bounded journal uses checked `fsync` checkpoints at begin, suite
entry/exit, summary and close. Writes handle short counts and EINTR; flushes
retry EINTR, errors remain sticky, and native close is never retried. Contracts
inject zero writes, ENOSPC, failed flush and failed close, enforce the 1 MiB cap,
reject oversized records, and reject final symlinks, FIFO and directory targets.
A child flushes a suite-entry record and calls `_exit(23)` without cleanup; the
parent verifies the record is readable afterward. This demonstrates process-exit
recovery on hosted Linux, not power-loss or directory-entry durability on PS4.

The eleven-suite runner now reports persistence failures explicitly and returns
failure even when the final flush/close fails after its summary. Its initial
flush checkpoint is covered by the watchdog. Successful schema-4 record ordering
is unchanged. No rotation or automatic deletion is implemented; a full journal
fails visibly. The console path remains `/data/totk-ps4-lab/diagnostic.jsonl`.

All six final bring-up jobs and repository checks passed at `5278669`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49097743591 and
https://github.com/the-drk/totk-ps4-lab/actions/runs/49097743593 .
Filesystem regressions passed at `dabedd6`, and I/O regressions at `4ac7017`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49097509486 and
https://github.com/the-drk/totk-ps4-lab/actions/runs/49097630338 .

No local C compilation, SDK installation, fresh SDK cross-build, package creation
or console deployment occurred in this pass. Toolchain inputs remain unpinned;
console storage behavior and package identity/artwork remain unvalidated. See
`FIRST-PACKAGE.md` for ordered approval/build/console gates and the conditional
1–3 focused working day estimate for an asset-free diagnostic PKG, not game boot.

## Real host registry plus dispatcher integration (2026-12-13)

The two-unit executable slice links unmodified pinned `hostfn.c` and `dispatch.c`
with original native memory adapters. All eight hosted jobs passed at `1862871`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49096673942 .
Cross-object ELF section coverage also passed all eight jobs at `7d615e0`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49096780467 .
The final absent-section control at `432088b` passed all eight jobs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49096869643 .
Repository checks passed at the same revision:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49096869629 .
All six final bring-up regression jobs passed at `432088b`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49096869669 .
The unchanged filesystem-query and I/O regressions passed at `7d615e0`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49096780410 and
https://github.com/the-drk/totk-ps4-lab/actions/runs/49096780396 .

Each six-lane Clang optimization/sanitizer matrix now repeats ten suites ten
times (600 suite executions). Added host-registry coverage includes 180 positive
suite executions with 14.4 million exactly counted concurrent host calls and
780 isolated host-registry fatal controls, in addition to existing dispatcher
and native memory contracts. TSan repeats six positive mode tests ten times;
intentional native faults/fatal children stay outside that lane.

The real registry discovers linked overrides/observers across two translation
units, honors dynamic override precedence, deduplicates identical registrations,
seals automatically at the first call, transports eight arguments, and restores
PC/LR across nested host calls and observer/original calls. Synthetic callee-saved
state and zero-argument calls are checked. Exact TLS-backed counting, disabled
counting, trace-only counting and quiescent reporting are exercised. Test-only
callbacks check the real registry's host-depth and blocking branches without
pretending to implement virtual-core scheduling.

Fatal controls require exact exit 70 plus diagnostic substrings for invalid
registration, argument bounds, observer misuse, capacity, late calls, direct bad
entry and return sentinel paths. The rejection executable has no linked tables;
an additional positive control checks absent weak ELF sections.

The `1862871` Clang `-O3` ASan/UBSan evidence artifact was downloaded and inspected:
all ten expected JUnit cases and source/reference identities were present.
Initial fixture builds failed until platform include paths and the loader-private
observer-registration declaration were supplied; the reference was never edited.
No C compilation, SDK build, game data processing or console execution occurred
locally. The platform-definition baseline remains 52: this increment supplies
no fabricated production loader or scheduler APIs. See `RUNTIME-HOST-CALLS.md`.

## Executable real dispatcher slice (2026-12-13)

Implementation/evidence revision `dd0a0f0` passed the complete eight-job dispatcher
workflow: https://github.com/the-drk/totk-ps4-lab/actions/runs/49095446995
The executable links the unmodified pinned `dispatch.c` to original native
allocation/protection adapters, synthetic target functions and explicitly
test-only scheduler/log/loading fixtures. This is the first executable proof
for this selected runtime unit, not a full game runtime link.

- Six Clang lanes (`-O0/-O2/-O3`, each unsanitized and ASan/UBSan) repeated six
  suites ten times: 360 suite executions, including 180 million-call chains,
  14.4 million concurrent dispatch calls and 1320 isolated fatal controls.
- Each lane additionally completed a million-call chain with a 256 KiB native
  stack. Modes 0/1/2 and both AB routing branches passed.
- TSan repeated all three dispatcher modes ten times without intentional native
  fault probes. Native allocator/protection static analysis passed.
- Native memory suites observed real SIGSEGV/SIGBUS denied-access signals,
  neighboring-page independence, concurrent allocation publication, deterministic
  failure rollback, and modeled 16 KiB rejection of 4 KiB permission requests.
- Exact JUnit coverage, all 22 fatal-control identities/exit codes, effective
  CMake flags and selected source/executable hashes were retained. The `-O3`
  ASan/UBSan artifact was downloaded and inspected.

Existing regressions also passed at `dd0a0f0`:
bring-up https://github.com/the-drk/totk-ps4-lab/actions/runs/49095447017 ;
I/O https://github.com/the-drk/totk-ps4-lab/actions/runs/49095447057 ;
repository checks https://github.com/the-drk/totk-ps4-lab/actions/runs/49095447022 .

Initial hosted attempts correctly failed on a pinned SIMD warning policy and a
test replacement function linked below the dispatcher's anchor window. The
reference remained unchanged: a source-specific warning exception and rerouting
to an already registered synthetic function corrected the laboratory build and
fixture. No local C compilation, SDK build or console execution was performed.

The required adapter baseline is now 52 definitions. The real-object audit also
requires all three dispatcher memory imports to resolve, with missing-service
negative controls. `plat_commit_info` reports documented unknown values, not
invented commit statistics. Allocations are intentionally process-lifetime.
The final import gate at `4421b1d` passed all six bring-up jobs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49095856768 ; repository checks
also passed: https://github.com/the-drk/totk-ps4-lab/actions/runs/49095856848 .
The pinned reroute implementation requests 4 KiB protection transitions and is
therefore unsupported on a 16 KiB native-page system by this strict backend.
See `RUNTIME-DISPATCH.md` for the complete production/test boundary and remaining
VM, scheduler, generated-header, graphics and console integration limitations.

## Read-only runtime filesystem query increment (2026-12-13)

The six-query backend and three original host suites were implemented through
`9022fcb`; evidence configuration was finalized in `978d13d`. Verification was
performed in GitHub Actions, not by local compilation or SDK execution.

- Final query matrix at `978d13d` passed all seven jobs:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49094147258
  Six Clang/GCC `-O0/-O2/-O3` ASan/UBSan lanes each repeated three suites 25 times
  (450 suite executions). TSan repeated two suites ten times; static analysis
  passed without suppressions. JUnit, selected CMake flags and binary hashes are
  retained in artifacts.
- The complete bring-up regression and new reference-rejection controls passed
  at `978d13d`:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49094147259
  The new query/descriptor suites are included in its repeated sanitizer gates.
- All seven existing I/O optimization/static-analysis jobs passed at `978d13d`:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49094147207
- Final repository checks at `978d13d` passed 27 Python tests, the tracked-path
  guard and both original host checks:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49094147211

The required external platform baseline is 49 definitions. Actual unmodified
`fs_host.c` object imports for kind, link count, enumeration, mtime, volume space
and last OS error now resolve to original adapters; missing-service negative
controls protect that gate. Runtime audit schema 3 fingerprints selected source
inputs, adapter/runtime objects and both partial links, records compiler/flags,
and rejects modified references even with the expected HEAD. Hosted disposable
clones verify rejection of tracked edits, untracked headers and wrong revisions
without mutating `refs/` or fetching more history.

The query tests use 4000 concurrent listings per suite execution, independent TLS
errors, recursive and early-stop callbacks, final-component symlink rejection,
hard links, dangling links, timestamps and space-output preservation. A 128-entry
oracle replaces a directory pathname inside a callback and verifies subsequent
metadata still comes from the open original tree. Fault tests exercise EINTR,
native errors, overflow, primary-vs-close error precedence and 2000 mixed cleanup
iterations with a process-local descriptor limit of at most 64.

The `3450441` GCC `-O3` query evidence and `8eea666` runtime audit artifacts were
downloaded and inspected; final `978d13d` Clang `-O3` query evidence was also
downloaded. No C suites, SDK builds or sanitizer tests were run
locally during this increment. An exploratory local read-only kit search failed
because of shell quoting; it supplied no evidence and was not retried. No kit or
reference files were modified.

PS4 API availability for the new backend has not been SDK-validated; source
inclusion in the compile-only archive is not a successful cross-build claim.
Writable/save operations, fibers/interruption, runtime direct-pointer VM and
graphics/audio/input remain missing. Final-component nofollow is not a sandbox,
and directory enumeration is not a snapshot. See `FILESYSTEM-QUERIES.md` for
deliberately strict special-file, metadata-failure and symlink semantics.

## Asynchronous I/O, scatter commits and native lock bring-up

Final implementation commit `44c319ad0d5ef961917ff20f4a6fa6f53f24e489`
passed all three hosted workflows:

- Six bring-up jobs, including ASan/UBSan, TSan, pinned CPU tests and adapter/real
  runtime object auditing:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/47704505136
- Seven optimization/static-analysis jobs: Clang and GCC at `-O0`, `-O2`, `-O3`,
  each repeating eleven I/O/lock suites 25 times (1650 suite executions across
  the six lanes), plus Clang static analysis:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/47704504956
- Repository checks: 23 Python tooling tests, tracked-path guard and both original
  host checks:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/47704504951

Hosted evidence includes JUnit, compiler/source/reference identities and executable
SHA-256 hashes. The final Clang `-O3` artifact was downloaded for inspection.
JUnit records final outcomes; the workflow/logs, not JUnit alone, establish the
requested repetitions. Executable lanes retain Jaguar flags with no AVX2/FMA.

The implementation adds eight-slot owned asynchronous I/O, copied scatter
descriptors, queued-only cancellation, retained terminal results and joined
shutdown. Vector transfers validate/stage all segments before one checked-memory
commit, with ordered overlaps. Tests include the 2000-transfer vector oracle,
250-round/2000-request cancellation/data/dirty oracle, 800 concurrent producer
submissions, eight constructor rollback stages and 100 full-queue teardown cycles.
Concurrent visibility covers 6000 vector writes, 6000 whole-region reads and
3000 dirty snapshots per suite execution.

Native recursive locks bring the enforced external platform baseline to 43
definitions. Tests cover 8000 nested updates, publication of 32 lazy locks and
seven isolated SIGABRT negative controls. Once publication now blocks on native
condition variables rather than timer polling, tests 15 observed parked waiters
and 102400 published reads, and avoids locked CAS for completed objects. The
aggregate diagnostic is eleven suites/schema 4. Intentional fork/abort lock tests
run under ASan/UBSan and optimization lanes, not TSan.

The initial queue increment exposed a TSan race in the failure-test
`live_threadattrs` counter: sanitizer thread startup also invokes wrapped native
attribute functions. Atomic accounting fixed the test; subsequent complete TSan
runs, including the final implementation, passed. This was not suppressed.

Five unmodified pinned runtime units compile (`kernel.c`, `ipc.c`, `fs_host.c`,
`dispatch.c`, `hostfn.c`). Two relocatable links resolve actual cross-unit/adapter
definitions without runtime stubs. Objects pass the pinned conservative x86-64-v2
ISA checker. Exact missing-generated-header gates remain: `layout.h` for memory
and loader, `romfs_config.h` for RomFS. Partial links are not executable runtime
links. See `RUNTIME-LINK-GAP.md` for the unresolved service inventory.

Local compilation was limited to the unavailable hosted SDK environment. Final
sources cross-compiled into the adapter archive and all twelve synthetic PS4
targets linked/converted with the existing kit. Changed OELFs passed segment
guards; hashes and provenance were regenerated for `44c319a` under
`/root/totk-ps4-lab-build/adapters/`. The kit's six pre-existing modifications
were preserved and fingerprinted. SDK/sysroot artifacts remain unpinned and
hosted SDK provisioning remains unconfigured.

No packages, deployments, console executions or game boot occurred. The previous
local non-sanitized Jaguar metadata SIGILL remains undiagnosed. Checked-copy
atomicity/tracking does not cover direct CPU pointers or GPU writes. Guest fibers,
interruption, runtime VM semantics, complete native thread services and
graphics/audio/input integration remain boot blockers. See
`ASYNC-IO-AND-LOCKS.md` for ownership and cancellation limitations.

## Read-only metadata and checked-memory streaming

Commit `f70dc8b` passed all six hosted bring-up jobs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/47701217993
Repository checks also passed:
https://github.com/the-drk/totk-ps4-lab/actions/runs/47701218086
The three new host suites passed five repeated TSan runs and the initial plus
ten repeated ASan/UBSan runs. They exercise real synthetic files, deterministic
syscall/allocation faults, unchanged failure outputs, a 1000-transfer independent
byte-array/dirty-page oracle, software-exclusive invalidation and 160 concurrent
256 KiB transfers per streaming-suite execution. The adapter audit enforced the
new 40-definition baseline and passed its ISA negative control. Existing CPU and
ten-suite diagnostic checks passed unchanged.

The file/stream sources compiled against the existing PS4 SDK in the adapter
archive, including its `stat` timestamp fields. The ten existing EBOOT targets
were retained and their manifest/provenance regenerated for `f70dc8b`; no new
file/stream executable was linked for PS4. The external kit's six pre-existing
modifications were preserved. Thirteen Python tests and the path guard passed.

Local non-sanitized WSL runs passed file fault and streaming suites. The Jaguar
metadata executable terminated with SIGILL locally; a separate x86-64-v2 metadata
build passed. This local Jaguar execution discrepancy was not diagnosed and must
not be counted as a pass; the hosted Jaguar sanitizer builds passed. Compilation
and hosted tests remain no evidence of console filesystem behavior or game boot.
See `FILE-STREAMING.md` for snapshot and instrumented-memory limitations.

## Instrumented tracking/exclusive validation

Commit `b1292bd` passed all six hosted bring-up jobs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/47700238547
The ten-suite diagnostic and standalone tracking tests passed five repeated TSan
runs and initial plus ten repeated ASan/UBSan runs. Coverage includes the
10,000-operation independent permission/data/dirty/CAS oracle, ABA and lifetime
monitor rejection, conservative same-page invalidation and 4000 concurrent
exclusive-loop increments per tracking-suite execution. Journal schema 3 checks,
CPU suites, object audit and the 35-symbol baseline passed. Repository checks:
https://github.com/the-drk/totk-ps4-lab/actions/runs/47700238696

The committed sources cross-compiled and linked into ten known synthetic EBOOT
targets using the existing kit. Changed OELFs passed the segment guard. Build
hashes and undefined-symbol inventories were regenerated with provenance for
`b1292bd`. Thirteen Python tooling tests passed locally. These results do not
validate native ARM exclusives, raw-pointer write tracking, rendering or console
execution. See `MEMORY-TRACKING.md` for instrumented-access-only guarantees.

## Lifecycle and checked memory validation

Commit `f383889` passed all six hosted jobs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/47699491369
The nine-suite aggregate runner and standalone lifecycle/checked-memory suites
passed five repeated TSan runs and the initial plus ten repeated ASan/UBSan runs.
Native-init/create failure injection passed under ASan/UBSan. Journal schema 2
validation passed including the negative exit/path controls. Object auditing,
the expanded 35-definition baseline and existing CPU checks passed.

The committed sources cross-built with the existing local kit into nine known
EBOOT targets, including standalone lifecycle/checked-memory tests and the
expanded aggregate runner. Changed OELFs passed the segment guard, and hashes/
undefined-symbol inventories were regenerated with provenance for `f383889`.
Thirteen Python tooling tests passed locally under WSL. No console execution,
package creation or external kit modifications were performed. See
`LIFECYCLE-AND-MEMORY.md` for timed-join and checked-access limitations.

## Unified diagnostic validation

Commit `401f504` passed all six hosted bring-up jobs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/47697859481
The seven-suite aggregate runner passed five repeated TSan runs and the initial
plus ten repeated ASan/UBSan runs. Standalone VM and injected-failure tests passed
ASan/UBSan, and the journal checker validated append, failure exit, symlink,
oversize and FIFO rejection. Existing CPU differential/sample suites, object ISA
audit and 32-function API baseline stayed green. Standard repository checks also
passed: https://github.com/the-drk/totk-ps4-lab/actions/runs/47697859415
Thirteen Python tests and the path guard passed locally under WSL Python.

The final committed sources were then cross-built again with the existing kit;
all seven EBOOT targets built and the new/changed OELFs passed the segment guard.
The evidence report was regenerated with source provenance for `401f504`.
These are host execution and PS4 compile/link/conversion results, not console
execution. Report-path behavior, watchdog exit, real page protections and
kernel synchronization remain unverified on hardware.

## Adapter PS4 cross-build (2026-12-06)

The subsequent unified diagnostic increment also cross-compiled, linked and
converted `vm_contract` and `totk_lab_diagnostic` successfully; both passed the
kit's OELF segment guard. The aggregate runner includes all seven suites,
including the pinned CPU/platform test. Seven known target output sets are
hashed by `tools/ps4_build_report.py` with undefined-symbol inventories. The
separate laboratory VM source also compiles in the adapter archive. No console
execution or packages were involved. See `DIAGNOSTIC.md` for exact scope.

Using the existing WSL kit and SDK, without installing dependencies or modifying
kit files, all six current adapter sources compiled with Clang 21.1.8 and Jaguar
flags into `libps4_adapter_compile.a`. Five synthetic contract executables
(`alloc_contract`, `thread_contract`, `sync_contract`, `event_contract`,
`platform_contract`) linked and converted to EBOOT. The kit's OELF segment guard
passed for each. Output: `/root/totk-ps4-lab-build/adapters/`.

Reproduce with `TOTK_LAB_EBOOTS=1 bash scripts/build-adapters.sh` using the same
externally provisioned kit. The script writes provenance before compilation.
The recorded kit still has six pre-existing toolchain modifications; SDK/sysroot
binaries are not pinned. This is not a clean-room reproducibility claim.

The read-only file adapter is compile-only here; its host filesystem fixture and
the CPU/platform integration test are not linked into these PS4 executables.
No EBOOT was executed, packaged, uploaded or deployed. Console-safe test entry/
exit, visible result capture and package identity still require review.

Latest hosted CPU/platform integration evidence:
https://github.com/the-drk/totk-ps4-lab/actions/runs/47696318589
All six jobs passed, including repeated ASan/UBSan and Clang TSan checks.

## Hosted bring-up baseline

The subsequent synchronization run
https://github.com/the-drk/totk-ps4-lab/actions/runs/47689385935 passed reader/writer
and condition-variable contract checks under ASan/UBSan and TSan, plus existing
CPU checks. Events and repeated stress checks were added afterward and require
their own run evidence; earlier green results do not cover later code.

Run https://github.com/the-drk/totk-ps4-lab/actions/runs/47688205823 passed:
ASan/UBSan platform-contract tests, upstream flag checks, atomic differential
checks (8 cases per sequence), and a sampled SIMD differential run (128 encodings,
4 cases, seed 1, no full validity census). Jaguar flags were used for CPU tests.
These are hosted Linux results, not Orbis or console correctness proof.

| Check | Result |
|---|---|
| Python tooling unit tests | 3 passed under WSL Python 3.12 |
| Original host probe | Compiled with Clang 21.1.8; CTest 1/1 passed |
| PS4 cross compilation | Compiled and linked with local ps4-kit/OpenOrbis, Clang 21.1.8 |
| EBOOT conversion | create-fself succeeded |
| OELF structure | Kit `check-oelf.cmake` reported segments OK |
| Reference fetch | PS4 port and PC recomp checked out at locked commits, no scripts executed |
| Vulkan, input/audio, game execution | Not implemented/tested |
| Package/install/console run | Not performed |

Output directory in WSL: `/root/totk-ps4-lab-build/probe`.
The external kit retained its six pre-existing modified toolchain files.
Build provenance records their combined Git diff hash, not the contents.

The minimal PS4 link initially failed create-fself for plain `getaddrinfo` and
`fstatvfs` imports. The scaffold now explicitly retains the corresponding libc
definitions (`getaddrinfo`, `fstatvfs`, `statvfs`) with `--undefined`, consistent
with the kit's documented wrapper-retention requirement. Kit files were not edited.

Additional PC source inspection confirmed Linux-only calls in
`runtime/platform/linux.c`: userfaultfd/PAGEMAP_SCAN, futex syscalls, gettid,
renameat2, signal/thread interruption and a shared synchronous fault handler.
Do not build this file for Orbis or treat it as a drop-in POSIX adapter.

## Evidence test lists

Some CI lanes require an exact set of test names. After adding a test, run
`python3 tools/check_evidence_coverage.py --build BUILD` on a build configured with
`TOTK_PC_SOURCE`; the bring-up workflow runs it on every push.
