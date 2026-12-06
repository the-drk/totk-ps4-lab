# Thread lifecycle and checked memory bring-up

## Thread ownership

The POSIX thread adapter now implements `plat_thread_join_ns`,
`plat_thread_detach` and `plat_thread_spawn` as well as ordinary creation/join.
The public handle has one reference and its running callback has another.
Detachment releases only the handle reference; final callback teardown releases
the other. Native mutex/condition storage is destroyed only on final release.
Completion and ordinary callback writes are published under a monotonic
condition variable. All initialization/create failures unwind initialized state.

One caller exclusively owns a public handle. Join, timed join and detach must
never race on the same handle. A successful join consumes it; a timed-out join
does not. A detached/spawned callback must own its argument or use data that
outlives it. Callbacks must return normally: native thread cancellation,
`pthread_exit`, exceptions escaping the callback, and non-local jumps out of the
adapter entry are unsupported. No priorities, affinity, interruption or guest
preemption are implemented.

Timed joins bound the wait for callback completion, not a hard realtime deadline.
After completion, portable POSIX still requires `pthread_join` to reap the native
thread, so scheduler delays and final native teardown can exceed the requested
duration. This limitation must be resolved/reviewed before a scheduler relies on
strict timeout behavior. A zero timeout polls callback completion.

The lifecycle suite checks retained handles after timeouts, callback publication,
64 completion/detach races, detach before completion, spawn, and invalid requests.
At most eight gate-blocked callbacks are created together, limiting default
16 MiB stack reservations to 128 MiB in this portion of the test. Static test
state lives for the process; arrival is not treated as proof of native teardown.
Host-only linker fault injection covers native mutex/condition/attribute/create
failures and recovery under ASan/UBSan. No fabricated native failures are enabled
in PS4 builds.

## Checked-copy guest permission experiment

`lab_guest_memory` is deliberately **not** an implementation of `plat_vm_*` and
cannot be used with the pinned CPU header's raw-pointer load/store helpers.
It provides a bounded offset-addressed copy API with 4 KiB software permissions
over the separate laboratory VM backing. Backing is RW and eagerly accessible
to the implementation; every guest access must pass through the checked API.
No raw backing pointer is returned. An internal mutex serializes permission
updates and copies. Entire crossing ranges are validated before any destination
or backing mutation. Invalid, empty, overflowing and inaccessible ranges fail.

This demonstrates a correctness-first way to represent mixed 4 KiB permissions
inside a 16 KiB host unit **only for instrumented accesses**. It does not make
unmodified lifted direct-pointer code safe. It has no executable view, fixed
guest layout, aliasing, sparse reservation, physical decommit, dirty tracking or
atomic guest operations. Inputs/outputs must be valid host buffers and must not
alias private backing. Destroy requires all users to be excluded; failed unmap
retains ownership. Permission revocation preserves bytes rather than pretending
to discard/decommit them.

Tests cover all 81 permission combinations for four guest pages, crossing
accesses, all-or-nothing rejection, revoke/restore, retained bytes, bounds and
2000 concurrent private-page copy roundtrips. The aggregate diagnostic now has
nine suites and emits schema 2 journals. Older schema 1 reports must not be
interpreted as coverage of these additional suites.

## Validation boundaries

These changes extend the symbol baseline from 32 to 35 platform definitions.
The nine-target PS4 build report includes standalone lifecycle/checked-memory
executables plus the aggregate runner. Local SDK compile/link/EBOOT conversion
is separate from hosted sanitizer execution; neither is console execution.
Asynchronous interruption, runtime VM and graphics remain absent. A host-tested fiber
adapter exists separately: [scheduler and fiber contract](SCHEDULER-CONTRACT.md).
