# Explicit native 16 KiB VM candidate

The performance-oriented integration direction selected after the VM design gate
is a **separate native-page API**, not x86 instruction emulation and not hidden
rounding of the pinned `plat_mem_*` interface. The validated pinned runtime and
`refs/` remain untouched. This candidate is not yet a runtime-consumer fork.

`src/experimental/native_vm16.{h,c}` implements aligned anonymous reservations,
commit, permission runs, decommit with fresh zero backing, state runs and write
tracking of native pointer stores at 16 KiB granularity. It rejects 4 KiB-only
operations rather than broadening them. Logical READ/NONE/reserved pages cannot
be made writable by the write-fault callback.

## Performance and synchronization contract

- Unwatched mappings have no per-store checks or faults.
- Watched pages start read-only. The first write marks a lock-free dirty flag
  and makes the native page writable; subsequent stores execute directly until
  reset. Concurrent first writers may each complete a fault. Tracking records a
  write attempt, even for a same-value store, not a checksum difference.
- Permission changes batch adjacent identical effective protections. Dirty
  reports are ascending and capacity-bounded; reset only rearms reported pages.
- Dirty flags are packed in lock-free 64-bit words, skipping 64 clean native
  pages per atomic load and locating set bits with trailing-zero scans. This
  reduces metadata/clean-scan work; it is not a console performance measurement.
- Reset and every mapping mutation require caller-enforced quiescence of all
  pointer users/handlers. Query-only reports may race writers. This explicit
  frame/epoch rendezvous avoids unsound global permission windows; it is **not**
  the pinned API's unspecified concurrent-reset policy. An adapter cannot hide
  this requirement from future consumers.
- No signal handler is installed by the backend. A fault router must check the
  access type, own dispositions/alternate stacks and hold VM lifetime externally.
  The isolated contract installs/restores SIGSEGV only for its own lifetime.
- mprotect is used inside the fault callback. Linux supports the native syscall
  path used in hosted tests; POSIX alone does not establish async-signal safety
  of the SDK wrapper. Its PS4 implementation still needs hardware verification.

Reservation uses a **non-fixed hint**, checking the returned address. A collision
may allocate elsewhere momentarily, but that mapping is discarded without ever
replacing foreign bytes. SDK wrappers may relocate hinted mappings, so successful
fixed guest-address coverage is not claimed. Large PROT_NONE mappings may consume
real backing under the installed kit policy; sparse multi-GiB reservation is an
open PS4 gate, not solved by this candidate. Owned decommit uses MAP_FIXED only
within its quiescent, exclusively owned reservation; fresh anonymous backing
guarantees zero semantics without relying on MADV_DONTNEED differences.

Native mapping errors after a multi-operation mutation begins are fatal rather
than returning metadata inconsistent with possible partial kernel changes.
Validation errors occur before mutation. Commit only accepts reserved pages;
it does not silently change already committed pages.

## Validation and next integration gates

The original contract covers real pointer stores (ordinary, same-value, memset,
atomic RMW), competing writers, bounded/sorted reporting, truncated reset,
READ rejection, collision byte preservation and zero-on-recommit with live
neighbors. It cross-builds to an SDK executable/EBOOT with segment checks.
Hosted sanitizer matrix results are recorded in the core bring-up ledger.

Initial five-contract matrix passed at `d163fc1`, ASan/UBSan optimization 0/2/3,
20 repetitions each: https://github.com/the-drk/totk-ps4-lab/actions/runs/49126035419 .
Further tests now add actual SIGSEGV rejection controls in hosted subprocesses,
metadata/mmap/mprotect failure injection and a single unaligned SSE store across
two native units. Expected-fatal child controls restore SIGSEGV default only in
the child; parent sanitizer instrumentation remains enabled.

Packed bitmap and boundary tests passed at `52abb21`, ASan/UBSan optimization
0/2/3, 20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49127284015 .

`vm_epoch.{h,c}` adds an explicit bounded-task rendezvous: pointer users enter
once per task and leave only after their last pointer access/handler. A
coordinator closes admission and waits for active users before reset/mutation.
No signal-handler locks are involved. Coordinator must hold no lease, and users
must not wait on it while leased; violating that rule deadlocks. The helper is
optional and not automatically applied to unrelated native threads. A four-writer
contract checks ordinary-data publication and exact dirty reporting across 200
reset epochs. SDK EBOOT builds pass; hosted epoch matrix passed at `1aeb3e6`,
ASan/UBSan optimization 0/2/3, 20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49127495739 .

`native_vm16_bench` records synthetic clean-scan, first-write, dirty-report,
already-dirty-store and reset costs for 4 MiB/64 MiB regions at sparse/dense dirty
fractions. Anonymous backing is pre-touched before timing. The separate hosted
workflow uses optimized unsanitized Jaguar-targeted binaries, bounded repetitions
and captures CPU/kernel/compiler/commit/binary hash alongside raw JSONL. Numbers
are diagnostic observations, not cross-host comparisons or PS4/FPS predictions.

Initial synthetic cost run at `864910b`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49127776358 .
On that hosted runner, a fully dirty 64 MiB reset took roughly 5.2-5.6 ms across
five samples; clean 64 MiB bitmap scans were usually about 113 ns per call.
These are Linux measurements only. The reset cost motivated contiguous-run
rearming: reported adjacent pages with the same effective permission now share
one mprotect call. Truncated report/reset still excludes every unreported page.
A wrapped-call control checks 63-page and 65-page runs each use one syscall.
Post-change validation and costs are tracked separately; no cross-run speedup
claim is made without accounting for runner differences.

The paired same-runner experiment at `4be1fa2` completed:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49128316416 .
Median reset costs, five alternating-order samples per variant:

| Region / dirtiness | Single-page baseline | Batched | Baseline / batched |
| --- | ---: | ---: | ---: |
| 4 MiB / 4 isolated pages | 17.6 us | 19.0 us | 0.93x |
| 4 MiB / fully dirty | 837 us | 24.3 us | 34.4x |
| 64 MiB / 64 isolated pages | 221 us | 223 us | 0.99x |
| 64 MiB / fully dirty | 13.9 ms | 438 us | 31.7x |

This supports batching **dense reset operations on that Linux runner**. Sparse
resets did not improve and slightly regressed; first-write trapping remains the
dominant cost for many workloads. It does not establish total-frame improvement
or PS4 performance. Raw JSONL, binary hashes and machine details remain artifacts.

The contract now includes a deterministic 3,000-operation reference model over
130 pages. It mixes commit/decommit/protection/direct writes and capacity-limited
query/reset, checking independent permission runs and readable bytes after every
operation. Failure controls additionally require abort on ambiguous protect/reset/
decommit failures and preserve the VM object when unmap fails so release can be
retried.

The expanded model/failure controls passed at `06f83a2`, O0/O2/O3 ASan/UBSan,
20 repetitions of each of the nine contracts:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49129374024 .

`lab_vm16_prepare_write` prepares byte-granular kernel/IO destinations without
relying on a user-space write fault from inside the kernel. It validates every
intersecting native page as logically RW before mutation, conservatively marks
all destination pages dirty, then unprotects the contiguous span. Short/failed IO
does not clear that conservative report. The caller holds a task lease through
actual completion, including asynchronous work. Invalid ranges/permissions fail
without mutation; native protection failure after publication aborts. A pipe-read
contract covers cross-page destination bytes, short reads, permission refusal
and a worker lease that extends through blocking IO. The core evidence set now
requires exactly ten contracts. Hosted validation of this extension is pending;
SDK compilation alone does not establish PS4 IO semantics. The ten-contract
extension passed O0/O2/O3 ASan/UBSan, 20 repetitions, at `6e4bc59`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49129916255 .

`native_layout16` is an asset-free pre-mapping planner, not a loader: it accepts
unordered byte spans only if they do not overlap, share compatible permissions
within each native page and completely cover every touched native page. It
rejects holes rather than silently making them accessible. Tests exhaust all 81
permission assignments to four adjacent 4 KiB spans, plus range/overflow cases.
It changes no mappings, guest addresses or generated layouts. SDK EBOOT/segment
checks pass; the eleven-contract hosted O0/O2/O3 ASan/UBSan matrix passed at
`6081dac`, 20 repetitions:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49130209182 .
The planner contract also compares 5,000 deterministic layouts with an independent
1 KiB occupancy oracle. These synthetic spans do not establish actual module
layout compatibility.

`native_dirty16` expands native dirty addresses into conservative 4 KiB logical
cache invalidations intersecting a byte range. It does **not** recover exact
4 KiB writes: all intersecting logical units of a dirty native page are invalidated.
Malformed/unsorted/duplicate input is rejected before output; capacity queries
return the required count without resetting source dirtiness. Tests include
5,000 independent bitmap/range/capacity oracle cases. This helper is not connected
to renderer consumers and owns no epoch. Callers must retain/report all source
entries until downstream invalidation completes. SDK EBOOT passes; hosted
validation passed as part of the twelve-contract O0/O2/O3 ASan/UBSan matrix,
20 repetitions, at `dda99d6`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49130782058 .
The IO contract additionally drains three dirty native pages through a one-entry
report buffer inside one closed epoch. It expands and applies all logical
invalidations **before** resetting each source report, checking exactly twelve
conservative cache-unit invalidations without omissions or duplicate delivery.
This demonstrates the transaction ordering in an isolated consumer, not renderer
integration or GPU synchronization.
The bounded transaction passed in the twelve-contract O0/O2/O3 ASan/UBSan matrix,
20 repetitions, at `1cf700c`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49130923088 .

Still required: native address reservation/backing verification, production
signal router integration and explicit
16 KiB-aware loader/memory/patch/plugin consumers; see `NATIVE-VM-CONSUMERS.md`
for the read-only consumer audit and next isolated contracts. No game-generated layout is
available here. No playable build or measured FPS improvement is claimed.
