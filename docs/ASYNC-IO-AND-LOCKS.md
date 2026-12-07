# Bounded asynchronous I/O and native recursive locks

## Queue lifetime and state machine

`lab_io_queue` is an original laboratory worker, not Horizon scheduling, a runtime
streaming replacement or an asynchronous guest VM pager. One native worker services
eight fixed request slots, in ascending ticket order. Every queue has its own
monotonically increasing nonzero tickets; a released ticket is never reused within
that queue. Tickets must not be passed between queues. Exhaustion rejects new work
rather than wrapping. Queue recreation starts a new ticket namespace.

Submission validates bounds and opens a private regular-file handle. Successful
submission transfers that handle to the queue, so later rename/unlink does not
redirect the read. A rejected submission closes its newly opened handle. A full
queue does not wait for a slot. Terminal but unconsumed results still occupy slots,
making both pending work and retained completions bounded. Request descriptor
arrays are copied; the caller may reuse them after submit returns.

States are `QUEUED -> RUNNING -> DONE` or `QUEUED -> CANCELLED`. Cancellation is
accepted only before the worker claims a request. It closes that request's private
handle and never commits bytes. Once running, cancellation returns false; there is
no unsafe interruption of file I/O or guest writes. A caller must not interpret a
failed cancellation as proof that no write happened. `poll` observes status;
`wait` uses a monotonic condition deadline and leaves output untouched on timeout
or invalid/stale ticket. Wakeups do not imply completion. `release` only reclaims
terminal slots. One waiter may release a result while another is waiting; the
other then receives invalid/stale rather than observing recycled storage.

Shutdown requires exclusive public ownership. It cancels all queued work, lets an
already-running read finish, joins the worker, destroys synchronization and frees
unconsumed results. It cannot promise a strict shutdown deadline if native I/O is
blocked. Every referenced guest region must outlive terminal observation, or the
entire shutdown if results were not consumed. The queue does **not** retain memory
regions or make concurrent `lab_guest_free` safe.

One worker stages at most 1 MiB at a time plus a 16 MiB requested native stack.
Eight slots each contain at most 16 scatter descriptors and own at most one file
handle. Submitters can temporarily hold additional handles before acquiring the
queue lock; the queue's persistent ownership is bounded, not the number of external
API callers. Underlying libc stack reserve/commit policies are platform-specific.

## Scatter/gather commit

`lab_stream_readv` accepts 1..16 segments from one live file, totaling at most
1 MiB. All ranges are checked, all bytes staged, and observable file identity is
checked across the entire batch. `lab_guest_writev` validates every destination
under one region lock before changing any bytes, dirty pages or monitor generations.
Overlaps are intentional and ordered: later descriptors win. Failed late reads,
invalid descriptors or inaccessible late destinations do not leave an earlier
segment committed. Successful segments mark dirty pages and invalidate software
exclusive monitors. Separate readers using the same checked API cannot observe
an intermediate segment of one commit.

The single-range stream call delegates to the vector path; asynchronous submissions
support both. This does not provide atomic source snapshots: timestamp/identity
checks still have the limitations in `FILE-STREAMING.md`. No direct CPU pointers,
GPU writes or arbitrary host accesses participate in this atomicity.

## Recursive locks

Three upstream recursive-lock entry points use native `PTHREAD_MUTEX_RECURSIVE`
storage, published lazily with acquire/release CAS. Losing initialization candidates
are destroyed. Partial unlocks retain exclusion; recursive trylock succeeds for
the owner. Native ownership, rather than guessed numeric thread IDs, is authoritative.
Wrong-owner unlock and unexpected native errors abort. The embedded `m` cannot be
used through ordinary `PlatMutex` operations, and owner/depth fields are not a
public introspection interface. Storage is process-lifetime because the upstream
contract has no destruction API. This backend must not link upstream `common.c`
alongside the existing event/once adapters: it would duplicate definitions.

The external definition baseline is now 43 (58 after the fiber and scheduling adapters, 61 after the clock adapter, 72 after the memory adapter, 92 after the file-system adapter, 97 after the process adapter, 101 after the interruption adapter). The aggregate diagnostic has eleven
suites and schema 4, and the build manifest expects twelve synthetic PS4 targets,
including standalone concurrent-vector visibility and recursive-lock contracts.
The queue/scatter host fixture tests are not part of the console diagnostic.

## Hosted validation design

- Existing ASan/UBSan and TSan lanes repeat the new contracts.
- Six additional lanes cover Clang and GCC at `-O0`, `-O2` and `-O3`, each repeating
  eleven I/O/lock suites 25 times with Jaguar flags. A static analyzer checks the
  original I/O and recursive-lock sources without suppressing findings.
- JUnit outcomes, source/reference commits, compiler identity and executable SHA-256
  hashes are retained in short-lived private Actions artifacts. Evidence generation
  rejects missing, duplicate, skipped or failed tests and tracked-source mutation.
  JUnit represents final test outcomes, not a per-iteration event journal.
- Queue tests gate the worker deterministically: capacity, FIFO with cancelled-slot
  reuse, running cancellation refusal, output preservation on timeout, path-handle
  lifetime, descriptor-copy ownership, permission changes at commit and joined
  shutdown are tested without arbitrary timing sleeps.
- Four producers submit 800 transfers; a failure suite exercises eight constructor
  rollback stages and 100 full-queue teardown cycles with exact handle accounting.
  A 250-round, 2000-request independent asynchronous oracle fills the queue,
  cancels a seeded subset and compares overlapping FIFO commits and exact dirty
  page unions against a plain byte-array model.
- A 2000-operation independent byte-array oracle compares vector writes/streams,
  page dirtiness, ordered overlaps, late-fault rollback and exclusive preservation.
- Recursive locks exercise 8000 nested updates and concurrent publication of 32 locks.
  Host subprocess negative controls require SIGABRT for four constructor failures
  and unowned, double or wrong-owner unlock. These intentional abort/fork tests
  run under ASan/UBSan and optimized lanes, not TSan's threaded-fork environment.
- Native blocking once publication replaces millisecond timer polling. A gated
  callback parks 15 observed waiters; independent-object nesting and 102400 reads
  test publication without lost wakeups. Callbacks run outside the shared gate;
  recursively entering the same once object remains prohibited. Storage reset
  requires excluding every caller. Callbacks must return normally.
- Concurrent vector visibility performs 6000 four-segment writes, 6000 whole-region
  reads and 3000 atomic dirty snapshots; readers cannot observe partial commits.

These checks do not establish console scheduling fairness, performance, thread-stack
budgets, filesystem correctness on hardware or game runtime boot.
