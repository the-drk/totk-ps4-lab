# Native-page consumer integration map

This is a read-only audit of PC reference `a08476d1d70f9b88148bf60b630d14201d849fcb`,
not a modified runtime fork. `native_vm16` is an isolated API candidate. No
generated layout, game source or assets were inspected or imported.

## Separate guest semantics from host protection

Do not replace every `4096`, `0xfff` or shift-by-12 with 16 KiB. ARM64 ADRP
decoding in `runtime/loader.c`, guest SVC alignment and guest-visible memory
queries have architectural semantics independent of host pages. Descriptor and
shader table capacities with the same numeric values are unrelated as well.

| Consumer | Existing coupling | Required integration gate |
| --- | --- | --- |
| `runtime/memory.c`, `reserve_at`, commit/protect wrappers | `PAGE=0x1000`; guest-visible mapping changes; lazy/freeze fault hooks | Distinct guest bookkeeping and explicit native-owned spans. Reject incompatible mixed permissions; no silent widening. Keep lazy/freeze features disabled until isolated equivalents are verified. |
| `runtime/loader.c`, module loading and layout checks | 4 KiB segment boundaries and module size rounding | Validate native permission compatibility from an asset-free segment manifest before any mapping. Keep instruction decoding masks unchanged. Generated-layout ownership remains in the layout generator, not backend rounding. |
| `runtime/dispatch.c`, dispatch slot patching | Temporarily changes a 4 KiB slot page RW then READ | Group host slots by native page; patch only with explicit reader quiescence. Existing 16 KiB allocation tests do not establish concurrent patch safety. |
| `runtime/cheats.c`, protected writes | Walks/protects 4 KiB spans | Defer optional patching until an explicit native-page transaction preserves neighboring permissions and excludes readers. |
| `runtime/vk_memory.c`, `ww_query` and generation tables | `GEN_PAGE_SHIFT=12`, bounded dirty arrays, query/reset from renderer paths | Retain 4 KiB logical cache indexing if useful, but conservatively invalidate all four logical units of each reported native dirty unit. That is explicit coarse invalidation, not exact 4 KiB write observation. Drain capacity overflow under one closed epoch. |
| `runtime/fs_host.c`, `runtime/romfs.c`, native reads | `mem_thaw` precedes kernel writes into guest buffers | A kernel write may return EFAULT rather than deliver a user write fault. Native write preparation must cover the complete buffer, validate permission, mark dirty conservatively and hold a task lease through completion. An async request must retain that lease until completion, not submission. |
| Guest scheduler/fibers | Native pointer users migrate across workers | Lease ownership is task-scoped, not TLS-scoped. No lease may be held while waiting on its own coordinator. Audit callbacks, worker jobs and GPU/IO ownership separately. |

## Required next isolated contracts

1. Asset-free segment planner: reject adjacent incompatible native permissions
   before mutation, overflow, overlap and out-of-reservation spans. Never infer
   actual generated module compatibility from synthetic layouts.
2. Native kernel-write preparation: a real pipe/file read into a watched mapping,
   exact dirty coverage, permission refusal and an asynchronous completion lifetime.
   Do not disable write tracking process-wide to make IO pass.
3. Native dirty-to-logical-generation conversion: conservative four-unit
   invalidation, partial query boundaries, report capacity and epoch-drained
   overflow, with exact cache-invalidation oracle.
4. Dispatch patch epoch: executing readers cannot observe torn slots or a writable
   unowned neighbor. A passing allocator-only native-page fixture is insufficient.

The first runtime integration must remain an explicit candidate, preserve pinned
references and declare changed semantics at every boundary. Full runtime link,
native exact-address availability, sparse backing, signal ABI, SDK handler-time
protection changes and console execution remain independent gates. No playable
port or console performance is established by this map.

## Isolated progress after this audit

`native_io16` now composes the production `plat_file_pread` adapter with explicit
native write preparation and a completion-scoped task lease. It refuses invalid
file offsets, zero-byte requests and denied destination spans, returns native
short reads/EOF, and leaves conservative dirty coverage even for EOF or IO errors.
It acquires its own lease: callers must not nest it inside another lease or a
closed coordinator epoch. The caller owns handle/VM/epoch lifetime and excludes
concurrent file close. It does not stage/roll back partially read bytes and is
not wired into pinned fs_host/romfs or async submission/completion plumbing.

The expanded IO contract uses an unlinked, still-open real file, rejects a
cross-native-page mixed-permission request without dirtying either page, checks
short-read bytes and unchanged tail, checks EOF's conservative dirtiness, and
resets reports only under a closed epoch. The existing blocking pipe completion
lease and bounded cache invalidation controls remain required. Compilation alone
is not hosted execution evidence for this follow-up.

- `native_layout16` now rejects incompatible/overlapping/holey synthetic layouts
  before mapping. It does not prove generated module compatibility.
- `native_vm16_prepare_write` and the pipe-read contract exercise conservative
  kernel-write dirtiness with a completion-scoped epoch lease. No upstream IO
  consumer has been changed.
- `native_dirty16` provides conservative logical invalidation expansion with
  required-capacity reporting and no source reset. The IO contract now drains a
  one-entry report buffer under a closed epoch, applying logical invalidations
  before source reset and checking complete coverage. Renderer integration and
  GPU synchronization remain pending.
- `native_vm16_dispatch_contract` exercises four synthetic executing readers,
  complete-call leases and 200 two-slot patch transactions. Slots separated by
  4 KiB share one explicitly owned native page; readers cannot enter while it is
  writable and resume only after reseal. A held callback checks that a coordinator
  waits beyond lookup through call completion. The hardware fault controls also
  reject writes to a sealed neighboring native page while the patch page is RW.
  This is not `rt_dispatch_reroute` integration: that pinned function still uses
  4 KiB protect calls and lacks a reader rendezvous. Production slot offsets,
  failure handling after an unsuccessful reseal and plugin lifecycle remain gates.

### Pinned dispatch integration

The [16 KiB reroute candidate](RUNTIME-DISPATCH.md#native-16-kib-rerouting)
now exercises the pinned slot writer under a complete-task lease. It groups
updates per owned native page, checks the logical permission requests,
rolls back rejected batches and aborts on failed resealing. A migration
contract composes the dispatcher and watched filesystem bridges. The
ordinary adapter still rejects unaligned protection requests.

### Dispatch epoch verification at `fd1750e`

Hosted O0/O2/O3 ASan/UBSan passed thirteen contracts × twenty repetitions
(780 executions), including the new complete-call dispatch consumer and expanded
hardware fault controls:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49147725128 .
All three downloaded evidence reports were checked for exact revision and
13-contract coverage. Local hosted compile and SDK EBOOT/segment gates passed;
Jaguar objects were not executed on the incapable local CPU or on a console.

At the same revision, core lifecycle/epoch TSan, the real pinned dispatcher
matrix, broad bring-up, filesystem queries, bounded IO stress, journal durability
and asset-free checks all passed. The new dispatch consumer itself ran under
ASan/UBSan, **not TSan**; the existing epoch primitive's TSan result does not
extend automatically to this consumer. The held-call scheduling probe is a
bounded test, not a formal proof of every coordinator interleaving.

### Async native IO queue and TSan consumer follow-up

`src/experimental/native_io_queue16.{h,c}` adds bounded ticketed async read
submission/completion (`LAB_IO16_CAPACITY = 8`) over `LabNativeVm16` and
`LabVmEpoch`. Submission opens a private `PlatFile` and acquires a task epoch
lease outside the queue mutex, holding that lease through worker completion or
queued cancellation. Preparation (`lab_vm16_prepare_write`) runs on the worker
only when a request begins executing, so cancelled requests leave zero dirty
bits and zero modified bytes. `tests/native_io_queue16_contract.c` checks
cross-page reads, coordinator epoch blocking during in-flight IO, queued
cancellation, permission refusal, worker IO errors, EOF/short reads, 200
concurrent producer transfers with `native_dirty16` expansion and shutdown
cleanup. Pinned `fs_host.c` and `romfs.c` remain unchanged.

Both `native_dispatch16_contract` and `native_io_queue16_contract` now run under
ThreadSanitizer in `core-races.yml` (validated locally 20x with GCC TSan) and
`native_io_queue16.c` joins `native-consumer-analysis.yml` under `clang
--analyze`. Hosted GitHub Actions and PS4 hardware runs remain pending.


### Watched images and cache invalidation

Use `lab_native_image16_load_watched` to build a synthetic data image for native
I/O. The caller owns the returned VM. Construction commits contiguous owned
pages, copies payloads, seals runs of equal permissions and clears initialization
writes before returning. The original untracked image API remains available.
The native diagnostic checks a sparse image with data spanning pages 63 and 64
and a no-access page in the third dirty bitmap word. The VM suite also uses
its fault router to check that two ordinary stores to a copied page generate
exactly one first-write fault, then repeats that check after a dirty reset.

Use the same `LabVmEpoch` for every task using the VM, including queued reads.
On a coordinator thread outside any lease, call
`lab_native_invalidate16(vm, epoch, accept, context)`. The coordinator waits for
outstanding tasks and keeps admission closed through the last reset. Each
callback sees up to 64 sorted 4 KiB addresses, four for each dirty 16 KiB
page. These addresses conservatively cover potential changes. A nonzero
return acknowledges the entire batch. If a callback returns zero, the drain
returns zero and leaves that batch and all later pages dirty. Make the callback
safe to retry and avoid work that needs another lease. Stop the queue and
all pointer users before freeing the VM and epoch.

The hosted queue contract uses an initialized four-page writable region,
a sealed page and an uncommitted hole. It checks rejected transfers, concurrent
reads and invalidations before reset. The synchronous I/O contract rejects a
middle batch across 35 sparse dirty pages and verifies exact retry coverage.
These tests use synthetic files and a synchronous cache callback. GPU completion,
production fault routing and PS4 behavior remain open.

### Pinned filesystem calls

The [hosted filesystem contract](RUNTIME-FS-HOST.md#watched-guest-file-io)
now connects three registered host calls to watched VM16 buffers. The
`lab_vm16_can_read` and `lab_vm16_can_write` checks inspect a nonempty
byte range without altering its protections or dirty bits. Read preparation
and write source checks share the same lease as the original filesystem
override. The pinned files remain unchanged. The async queue is separate.

### Protected-write patch consumer (`native_patch16`)

`src/experimental/native_patch16.{h,c}` adds transactional multi-span writes
(`lab_patch16_apply`) over `LabNativeVm16` and `LabVmEpoch` for protected
guest/patch regions (the `runtime/cheats.c` consumer gate in the table above;
pinned `cheats.c` itself remains unmodified). Each transaction enters an epoch
write window (`lab_vm_epoch_begin`), validates that every span fits safely and
covers only `LAB_VM16_READ` or `LAB_VM16_RW` pages, unseals any `READ` pages to
`RW` with immediate rollback on partial `lab_vm16_protect` failure, marks dirty
state via `lab_vm16_prepare_write` before `memcpy`, and reseals opened `READ`
pages while admission remains closed (aborting fail-closed if reseal fails).

`tests/native_patch16_contract.c` exercises invalid/overflow/`NONE`/`RESERVED`
rejection without state mutation, 4 concurrent reader threads across 200
cross-page `READ`/`RW` patch rounds, resealed protection checks, and watched-VM
`READ` patching without faulting. `tests/native_patch16_failure_contract.c`
uses `--wrap=lab_vm16_protect` to test open-phase rollback back to `READ` with
unchanged bytes and child `SIGABRT` fail-closed termination on reseal failure.
Local Clang Jaguar builds, GCC TSan (20x), GCC ASan/UBSan O0/O2/O3 (10x), and
`clang --analyze` pass; hosted CI and PS4 hardware runs remain separate gates.

## Bounded compressed resource loading

The hosted M5 contract decodes a single dictionary-free Zstandard frame into
a read-only 16 KiB image. The caller supplies the exact decoded length.
The prototype caps compressed and decoded input at 16 MiB each and rounds
the final mapping up to a whole page with zero padding. Decoding uses a private
buffer, so loading temporarily holds both the decoded buffer and the final
mapping. The one-shot decoder uses the destination for its history.

The test covers frames with and without a declared content size, incorrect
output lengths, truncated data, trailing bytes, multiple frames, checksum
failure, skippable frames and address collisions. A successful retry at the
same address checks that rejected input leaves the target available.

The file entry point takes an open handle and an offset/length pair. It
validates the range before staging the compressed bytes with positional reads,
then compares file identity and metadata before decoding. The caller owns
the handle and excludes writers for the duration. This path can hold a separate
compressed buffer during image creation. The contract uses a sparse synthetic
container with two frames beyond 4 GiB and tests short reads, early EOF, I/O
errors, invalid ranges and a detectable size change during the read.

Configure the hosted build with `-DTOTK_LAB_HOST_ZSTD=ON` and an installed
libzstd development package. Build `native_zstd16_contract` and run
`ctest -R '^experimental_native_zstd16_contract$' --output-on-failure` in
the build directory. CI retains the selected header and library hashes.
Private resource indexing and a pinned console libzstd build remain open.
