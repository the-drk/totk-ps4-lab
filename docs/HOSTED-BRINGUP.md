# Hosted bring-up

Heavy CPU checks run on GitHub's Ubuntu runners, not the developer laptop.
`Asset-free runtime bring-up` runs on relevant main-branch changes and can be
dispatched manually. Jobs are bounded to 15–25 minutes, with stale runs cancelled.
No SDK, game input, private save, generated game code or game shader is used.

## Current checks

- Bounded asynchronous I/O/scatter commits, blocking once publication and native
  recursive locks now have dedicated tests. Clang/GCC `-O0/-O2/-O3` hosted lanes
  repeat eleven I/O/lock suites 25 times, preserve JUnit/compiler/source/binary-hash
  evidence and run static analysis. The external baseline is 56 definitions (43
  plus five fiber and eight scheduling-primitive functions) and the console diagnostic is eleven suites/schema 4.
  See [async I/O and locks](ASYNC-IO-AND-LOCKS.md).
- A fiber adapter (`plat_fiber_*`) has contract tests for callee-saved registers,
  MXCSR/x87 state, stack alignment, 128-fiber isolation, 40,000 cross-thread
  migrations, a guard-page fault, fork-based misuse deaths and injected
  mmap/mprotect/munmap/calloc failures. Both ASan/UBSan and TSan lanes run them.
  They are standalone, not part of the console diagnostic, and not a guest
  scheduler, interruption or console result. A small scheduling-primitive adapter
  (yield, thread identity, priority as a hint, CPU time as unknown) has its own
  contract test in the same lanes. See
  [scheduler and fiber contract](SCHEDULER-CONTRACT.md).
- Selected real pinned runtime units compile and undergo two relocatable links
  without runtime stubs. Missing generated-header boundaries remain explicit;
  the gate inventories unresolved platform services rather than pretending the
  laboratory APIs satisfy them. See [runtime link gap](RUNTIME-LINK-GAP.md).

- Read-only file metadata/whole-file reads and staged file-to-checked-memory
  transfers have dedicated host fixture and fault suites. Both sanitizer lanes
  repeat them, including a 1000-transfer byte-array/dirty-page oracle and 160
  concurrent transfers. The required external adapter baseline is now 40
  definitions. File fixtures remain outside the console diagnostic, and the
  stream bridge does not implement a game filesystem or direct-pointer pager.
  See [file streaming](FILE-STREAMING.md).

- The ten-suite diagnostic includes software dirty-page snapshots and checked
  little-endian CAS/generation-exclusive operations. A seeded 10,000-operation
  independent byte-array oracle checks permissions, bytes, dirty snapshots and
  CAS outcomes. Tests cover ABA, same-value/page writes, stale region lifetimes
  and concurrent exclusive increments. These are serialized instrumented-memory
  experiments, not native ARM monitor emulation or direct-pointer write tracking.
  See [memory tracking](MEMORY-TRACKING.md).

- Extended thread ownership checks exercise timed join, detach and spawn, with
  callback/public-handle references and host native-init/create fault injection.
  Checked-copy memory tests exhaust 81 mixed 4 KiB permission combinations and
  crossing accesses on 16 KiB backing. Both new suites run standalone and in the
  expanded nine-suite diagnostic under repeated sanitizers. These experiments
  do not provide guest fibers, hard realtime joins or direct-pointer guest VM.
  Details: [lifecycle and memory](LIFECYCLE-AND-MEMORY.md).

- The unified seven-suite diagnostic runs under repeated ASan/UBSan and TSan.
  Its host journal checker tests complete ordered results, append, negative exit,
  symlink/FIFO rejection and the report size cap. A separate bounded VM experiment
  tests whole-granule RW/read/none cycles and injected OS failures without causing
  deliberate faults. See [diagnostic scope](DIAGNOSTIC.md). Neither component
  implements guest VM, scheduling or graphics. PS4 EBOOT conversion was checked
  separately with the existing local kit; hosted PS4 provisioning is still blocked.

- An original synthetic CPU/platform integration test includes the pinned `cpu.h`
  directly (no copied helpers or fabricated runtime-service stubs). Four adapter
  threads start behind a manual-reset event, use separately aligned `Cpu` states
  and private buffers, and publish completion through events before join/free.
  Checks cover unaligned ordinary memory helpers, representative NZCV conditions,
  default FP thresholds, state isolation and 8000 shared 64-bit exclusive-loop
  increments. Deterministic tests check stale values and consumed monitors.
  CAS retries and CTest execution are bounded. Actions repeats the test under
  ASan/UBSan and TSan. This is not generated guest code, dispatch, fibers, an ARM
  scheduler or a VM mapping test. It does not validate ABA detection (the upstream
  value-based monitor cannot provide it), 128-bit exclusives or FP execution.
  Both sanitizer lanes use Clang because `cpu.h` transitively includes SIMD
  helpers with Clang-only builtins. Pinned runtime headers are system includes
  for this target; original test and adapter sources retain strict warnings.

- Read-only file handles normalize both separator styles, reject directories,
  preserve independent read offsets through `pread`, retry interrupted reads and
  report EOF/short reads. Offsets/ranges beyond signed 64-bit limits are rejected.
  EFAULT is mapped to the header's -2 result; other read errors return -1. No
  read-only-page fault probe has been run. A live read must never race close.
  Synthetic fixtures test 2000 concurrent reads, tail reads, EOF, missing paths,
  normalization and invalid offsets. Tests use only temporary host-generated data.
  This does not establish save-path safety, durability, Orbis I/O behavior or
  RomFS streaming performance. Atomic save writing/rename remain unimplemented.

- The aligned-allocation subset uses `posix_memalign` and the matching `free`.
  It rejects zero sizes, invalid/small alignments and requests beyond PTRDIFF_MAX;
  it does not round sizes. Synthetic tests cover non-multiple sizes and alignments
  through 16 KiB. These are heap allocations, not guest VM reservations, GPU memory,
  physical alignment or proof of working Orbis allocation wrappers.
- `ci/adapter-api-baseline.json` lists 35 required external definitions. The object
  audit fails if any disappear or stop matching the preprocessed declarations.
  The previous report contained 27 adapter definitions out of 165 external header
  declarations; this is symbol coverage, not a percentage of runtime completion.

- A separate object-audit lane compiles every adapter C file at x86-64-v2,
  a deliberately stricter subset than Jaguar (no AVX/BMI). The pinned upstream
  ISA checker scans these objects; an explicit AVX negative-control object must
  fail the checker. IFUNC symbols are rejected. This audits only these small,
  unsanitized host objects, not the final executable, system libraries, generated
  game code or PS4 ABI. Jaguar production-target checks remain separate work.
- A preprocessed-header/object-symbol report lists implemented and missing
  external platform functions. The declaration extractor is lexical, not an ABI
  parser; its active header branch is Linux, not Orbis. Symbol presence does not
  establish correctness. Missing functions are expected and remain undefined.

- A pinned PC reference is fetched at the commit in `sources.lock.json`.
- Original contract tests compile against its real `platform.h` and exercise
  CAS/xadd conventions, integer counter scaling and MXCSR save/restore.
- The new POSIX time subset runs under ASan/UBSan on the hosted Linux runner.
  It uses monotonic deadlines and interrupt-aware relative sleeps, without Linux
  userfaultfd, futex or clock_nanosleep dependencies. It is not a complete adapter.
- Upstream flags, atomic and sampled SIMD checks run against the locked runtime
  and lifter. Atomic/SIMD cases use explicit Jaguar flags, fixed seeds and a bounded
  sample. SIMD skips the expensive full encoding-validity census.
- A source inventory reports known Linux-only VM/syscall/context dependencies.
- The original thread subset implements create, explicit stack sizing, join and
  once-only callback publication. Tests repeat 32 rounds of four contending threads
  and check ordinary-data visibility, exactly-once execution and creation failures.
  Names are not applied yet. No timed join, detach, affinity, priorities, fibers or
  asynchronous interruption implementation is provided.
- The original page-state model exhausts all 256 permission combinations within
  one 16 KiB host page and tests transactional rejection of invalid ranges.
  Mixed guest permissions are flagged, never silently widened. This is bookkeeping
  only: no Orbis mappings, alias implementation, zero-fill or fault recovery yet.
- CI retains text logs and the inventory as short-lived evidence artifacts.

**Host success is not a PS4 hardware result.** The runner may support instructions
Jaguar does not; compiler flags alone do not audit target attributes or inline
assembly. Exhaustive SIMD coverage, final-object ISA auditing, Orbis compilation
and hardware validation remain separate gates.

## Using Actions

```bash
gh workflow run bringup.yml --repo the-drk/totk-ps4-lab
gh run list --repo the-drk/totk-ps4-lab --workflow bringup.yml
gh run view <run-id> --repo the-drk/totk-ps4-lab --log-failed
gh run download <run-id> --repo the-drk/totk-ps4-lab --dir build/ci-evidence
```

## Cross-compilation policy

No hosted SDK auto-install is enabled. Workspace rules prohibit that, and the
local SDK uses uncommitted kit changes that must not be silently replaced.
Before a hosted EBOOT lane, explicitly approve either a public-source toolchain
bootstrap with immutable hashes and reviewed compatibility patches, or a
license-reviewed, hash-verified SDK/sysroot artifact.

Do not use a mutable `latest` container as an undocumented toolchain pin. MW3
Actions are a procedural reference, not proof their cached SDK or Mesa can be
reproduced unchanged. No game-bearing artifacts may be reused.

## Next implementation gates

1. Establish the CPU/header baseline in Actions; surface integration issues.
2. Extend the tested 4 KiB guest / 16 KiB host page-state model with ownership,
   alias and dirty-generation semantics before implementing kernel VM operations.
3. Define mutex/condition-variable contracts against the guest scheduler; do not
   copy Linux futex code or fake asynchronous interruption success.
4. Approve a reproducible hosted toolchain lane, then cross-build the same contract
   test (`TOTK_PC_SOURCE` is supported by the PS4 CMake build).
5. Add on-console logging and capability reporting before game boot work.

## Thread prototype limits

## Synchronization prototype

The event layer now implements manual and auto reset using the tested mutex and
condition contracts. Auto signals retain one token and repeated sets coalesce;
manual signals remain set until reset. Timed waits recompute remaining time from
the original monotonic start after wakeups, rather than restarting the timeout.
Event initialization must happen once before publication; destruction or reuse
is not supported by this process-lifetime prototype. Reset does not promise to
release a waiter that has not yet consumed a signal.

Event tests check zero-time polling, initially signaled state, token coalescing,
timeout, manual persistence/reset, multi-waiter broadcast and one-at-a-time auto
consumption. Startup/progress handshakes avoid relying on fixed sleeps. All waits
are bounded by CTest's process timeout; a deadlock is a test failure, not a hang
of the whole runner. Synchronization suites repeat five times under TSan and ten
additional times under ASan/UBSan. This increases coverage, not proof of all schedules.

`sync_posix.c` implements zero-initialized reader/writer locks and condition
variables with a private POSIX mutex/condition gate. Waiting writers block new
readers. Condition waits atomically release that same gate and reacquire public
exclusive ownership before returning, including on timeout. Timed waits require
monotonic condition-clock support; unavailable support aborts instead of silently
using a different clock. Orbis availability remains unverified.

Storage is process-lifetime because the pinned interface has no destroy operation;
do not create unbounded temporary locks. POSIX cancellation, recursive locking,
ownership diagnostics, priority inheritance and fairness guarantees are not
implemented. Signal/broadcast callers must use the associated lock and predicate
discipline. Tests exercise exclusive contention, overlapping readers, exclusion,
timeout reacquisition and broadcast publication under ASan/UBSan and TSan.

### Thread limits

The 16 MiB default reserved stack follows upstream's contract; POSIX/Orbis backing
behavior must be measured rather than assumed lazy. Handles have unique ownership
and may only be joined once, by another thread. Callback cancellation/thread exit
and recursive initialization of the same once object are not supported. The once
prototype uses acquire/release atomics and 1 ms blocking polling while another
callback runs; it is not intended for hot paths or final scheduler integration.
Unimplemented platform functions have no definitions, so linking a runtime that
requires them fails rather than silently claiming they work.
