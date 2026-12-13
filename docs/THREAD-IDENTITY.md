# Native thread identity and yield bring-up

The original `thread_identity_posix.c` adds `plat_thread_id` and `plat_yield` to
the pinned platform interface (now 57 required definitions with CPU accounting). Linux uses the actual
`gettid` syscall; PS4 uses `scePthreadGetthreadid`, whose export was confirmed in
the installed SDK's `libkernel.so`. The native ID is checked for a positive 32-bit
value. No synthetic ID registry, cached TLS pointer, priority or affinity policy
is introduced. The noinline ID query runs on the executing host thread, which
matters for the future migratable-fiber backend.

The eight-thread synthetic contract checks live-ID uniqueness, stable repeated
queries, yielding and (on Linux) equality with the native syscall. Actions runs
it under ASan/UBSan and ThreadSanitizer. Local compilation passed for hosted
Jaguar and the real PS4 adapter archive; console execution remains unverified.
The runtime object audit now requires the real kernel object to resolve both
imports. CPU accounting now has a native implementation below; fibers and
asynchronous interruption remain isolated candidates. Native IDs and yield alone
do not implement the guest scheduler.

CPU accounting now registers a native pthread CPU clock on first identity query.
Cross-thread reads hold a lifetime gate; a pthread-key destructor removes the
registration on exit. Unknown/unregistered IDs return zero, and no guessed clock
encoding or wall-clock approximation is used. The cycles API reports nanoseconds,
as the Linux contract does, and retains no observer-owned handles. The contract
checks a native self-clock oracle, busy-thread progress, cross-thread queries,
unknown IDs and retirement after join. SDK compilation, executable linking and
EBOOT conversion passed; **PS4 clock behavior is not hardware-verified**.
The contract additionally churns 64 targets while two observers repeatedly read
clocks and forget observer state across thread-exit destructor boundaries. Each
post-join lookup must be retired. This stresses registry lifetime, not native
PS4 clock-ID behavior or CPU-time-versus-wall-time equivalence.

The expanded dispatcher workflow at `6be5f32` failed its exact-coverage evidence
step after executable tests passed: the checker still expected the old ten-case
set, not the expanded sixteen. The correction explicitly requires all six new
native-page cases, hashes their fixture/binaries and adds missing/extra coverage
negative tests. No coverage check is loosened to accept arbitrary test names.
