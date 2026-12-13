# Native thread identity and yield bring-up

The original `thread_identity_posix.c` adds `plat_thread_id` and `plat_yield` to
the pinned platform interface (54 required definitions). Linux uses the actual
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
imports. CPU accounting, fibers and asynchronous interruption remain missing;
native IDs and yield alone do not implement the guest scheduler.

The expanded dispatcher workflow at `6be5f32` failed its exact-coverage evidence
step after executable tests passed: the checker still expected the old ten-case
set, not the expanded sixteen. The correction explicitly requires all six new
native-page cases, hashes their fixture/binaries and adds missing/extra coverage
negative tests. No coverage check is loosened to accept arbitrary test names.
