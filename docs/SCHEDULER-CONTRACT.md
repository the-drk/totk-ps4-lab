# Guest scheduler and fiber contract

Written 2026-12-07 against pinned `pc-recomp` `a08476d1d70f9b88148bf60b630d14201d849fcb`
(`runtime/kernel.c`, `runtime/platform/platform.h`, `runtime/platform/linux.c`).
Status: section **F (fibers) is implemented and tested on a host**; sections **I
(interruption)** and **P (priority, yield, affinity, accounting)** are specification
only. Nothing here has run on a PS4. See [section 7](#7-what-this-does-and-does-not-prove).

## 1. Ownership

The **runtime's `kernel.c` owns the guest scheduler**: three virtual application cores,
priority-ordered grants, preemption requests, priority inheritance, Horizon fibers and
threads. This laboratory does not reimplement it and never edits `refs/`. What the lab
owns is the **platform adapter** underneath: the primitives `kernel.c` calls through
`platform.h`. This document specifies those primitives for Orbis and the tests that gate them.

## 2. What the pinned runtime requires

| Primitive | How `kernel.c` uses it | Linux backend | Lab status |
|---|---|---|---|
| `plat_fiber_*` (5) | One host fiber per guest fiber (`HOST_STACK` = 256 MiB reserved, up to `FIBER_MAX` = 1024), each with its own `Cpu`. A fiber may resume on another thread. `ExitThread` on a fiber unwinds by switching to the thread's own context. | Hand-written register swap; guard is a hard-coded 4 KiB `mprotect` whose failure is ignored. | **Implemented**, F1–F10 |
| `plat_intr_*` (4) | Asynchronous preemption: a waiter stops the core owner, reads `rip`/`rsp`, and redirects `rip` to `kern_ap_stub` only when `rip` is inside lifted code and the owner's host depth is 0; otherwise the owner is only marked. | Signal handshake (`SIGRTMIN+4`, `SA_ONSTACK`), 200 µs stop timeout. | Not implemented |
| `plat_thread_priority`, `_set_priority`, `_priority_get` | Seven Windows-style levels. | Mapped to nice values, silently skipped when the process could not raise them again. | Not implemented |
| `plat_yield` | Core hand-off when a spinner has waited past its threshold. | `sched_yield` | Not implemented |
| `plat_thread_affinity`, `plat_cpu_usable`, `plat_thread_id`, `plat_thread_cpu_ns`, `plat_thread_cycles(_forget)` | Pool sizing, per-thread accounting for scheduler traces. | `sched_*`, `/proc` | Not implemented |

Scheduler behaviour that the primitives must support, as documented in `kernel.c`:

- Grants go to the lowest priority value first, then first come. A waiter marks **one**
  worse owner per better waiter; an owner gives its core up at its next SVC, indirect call
  or host-call return.
- Interruption is a second line: a waiter spins about 250 µs, then may interrupt the same
  owner at most once per millisecond. Owners holding a host lock, inside a host call, or
  with Horizon's preemption-disable count set are never redirected.
- Priority inheritance and the preemption-disable count are independent of interruption.
  Upstream documents `TOTK_ASYNC_PREEMPT=2` as "inheritance and disable, no interruption",
  and records waits of 16 ms and more without interruption. Treat that as a degraded,
  not a broken, mode; it is the first thing to try on a console.

## 3. Fiber contract (F), implemented

Implementation: `src/platform/fiber_posix.c` (System V x86-64 only, original code).
Inspection API for tests and diagnostics: `src/platform/lab_fiber.h`.
Tests: `tests/fiber_contract.c`, `tests/fiber_failure_contract.c`.

- **F1 Creation.** Stack bytes are rounded up to the host granule `max(page size, 16 KiB)`
  (the `lab_vm` convention). The lowest granule is an inaccessible guard. A stack under two
  granules, a zero stack, a NULL function, or arithmetic overflow returns NULL. If the guard
  cannot be made, creation fails; overflow protection is never silently absent. A failed
  creation changes no accounting.
- **F2 Entry.** `fn(arg)` starts on the new stack with the System V alignment (`rsp` = 8 mod 16
  at entry). `fn` must never return; returning aborts with a diagnostic.
- **F3 Floating-point state.** A switch preserves callee-saved registers, MXCSR and the x87
  control word. A new fiber starts from the defaults (MXCSR `0x1f80`, x87 `0x037f`), not from
  its creator's values. FP control state is per fiber, not per thread.
- **F4 Own context.** A thread calls `plat_fiber_self` before its first switch. It is
  idempotent on the thread's own context. `plat_fiber_unself` is valid only there. A thread's
  own context owns no stack and must not be freed.
- **F5 Migration.** A suspended fiber may be resumed by any thread. Its saved context is
  complete only once code on the destination side has begun running. A resumer must not hand
  the fiber it left to another thread before that point; `kernel.c` does this with its
  `leaving` / `running` handoff. The adapter cannot detect a violation.
- **F6 Thread identity.** Code on a fiber must not rely on a thread-local address or a
  thread identity cached across a switch. This is not theoretical: while writing the
  migration test, `pthread_self()` (a `const` function) was hoisted out of the loop by the
  compiler and the test reported zero migrations. The adapter reads its own thread-local state
  only through `noinline` accessors; the test reads identity through a syscall.
- **F7 Misuse aborts.** Switching without `plat_fiber_self`, to NULL, or to the running
  fiber; freeing the running fiber or a thread's own context; `plat_fiber_unself` on a fiber;
  and a fiber function returning all print a diagnostic and `abort()`.
- **F8 Free.** Only for a fiber nobody runs. Frames abandoned mid-run are not unwound: no
  destructors or cleanup attributes on fiber stacks. A failed unmap keeps ownership and
  accounting, and a retry after recovery releases it.
- **F9 Accounting.** `lab_fiber_live_count()` and `lab_fiber_reserved_bytes()` (guard
  included) exist so a memory budget can be enforced and reported.
- **F10 Sanitizers.** ASan and TSan fiber annotations are compiled in when the sanitizer is
  active, and stacks abandoned mid-run are unpoisoned before unmapping.

## 4. Interruption contract (I), specification only

- **I1** `plat_intr_self` is called by the thread that may later be stopped; NULL on failure.
- **I2** `plat_intr_stop` returns 1 only with the target stopped and its `rip`/`rsp` read.
  A target blocked inside the OS may never run a handler; the call must then time out
  (upstream: 200 µs), return 0 and leave the target untouched.
- **I3** While a target is stopped the caller must not wait on anything the target could
  hold. On the console that includes the kit's wrapped allocator and stdio: no `malloc`,
  `printf` or logging between stop and resume.
- **I4** `plat_intr_resume(to)` continues at `to` (if non-zero) or where it stopped. Failure
  returns 0 and the target continues where it stopped.
- **I5** The handler runs on an alternate stack, is async-signal-safe, and must coexist with
  the kit's crash handlers and any future fault-based write tracking.
- **I6** Facts to establish on the kit before writing any code: the signal number to use
  (`SIGRTMIN+4` is Linux-specific), the Orbis `ucontext` register layout, `pthread_kill`
  availability, and signal delivery latency to a thread blocked in the kernel. Upstream's
  System V `kern_ap_stub` already preserves the 128-byte red zone.

## 5. Priority, yield, affinity, accounting (P), specification only

- **P1** Seven levels. An implementation may skip a change it could not undo; upstream's
  Linux backend does exactly that. The guest scheduler is virtual, so host priority is a hint,
  and the runtime must behave correctly if every call is a no-op.
- **P2** `plat_yield` gives the rest of the slice to another ready thread; it may return at once.
- **P3** Affinity masks are bit n = processor n; return the previous mask, 0 on failure. The
  three guest cores are independent of host cores; the host needs more threads (render, audio,
  I/O, workers) than three.
- **P4** `plat_thread_cpu_ns` and `plat_thread_cycles` return 0 for "unknown". They feed
  scheduler traces, not correctness.

## 6. Open risks, none verified on hardware

| # | Risk | What is needed |
|---|---|---|
| R1 | Upstream reserves **256 MiB per guest thread and per guest fiber**, up to 1024 fibers. That is only workable with lazy commit and a large address space. Whether Orbis maps anonymous memory lazily, and what the address-space and direct-memory limits allow, is unknown. The lab adapter takes the size as a parameter, but `kernel.c` hard-codes it, so changing it means a patched fork or an override. | Probe on the console; decide between a fork and a smaller reservation. |
| R2 | The guard is one 16 KiB granule, not upstream's 4 KiB. Whether Orbis `mprotect` honours `PROT_NONE` at that granule is unverified. | `fiber_contract` on the console. |
| R3 | `fiber_posix.c` is the first lab code to use `__thread`. Support under the kit and OpenOrbis is unverified. | Build and run; fall back to `pthread_getspecific`. |
| R4 | `MAP_NORESERVE` and `MAP_STACK` are used only where defined. | Same. |
| R5 | Signal-based interruption versus the kit's crash infrastructure (I5). | Design before I1–I6. |
| R6 | Userspace CET shadow stacks (opt-in on Linux hosts) would fault on manual stack switching. Not applicable to the console. | None. |

## 7. What this does and does not prove

**Evidence gathered (host, 2026-12-07).**

- `fiber_contract` and `fiber_failure_contract` pass with clang 18 and gcc 13 at `-O0`, `-O1`,
  `-O2`, `-O3` and `-Os`.
- They pass under gcc ASan+UBSan (10 repeats) and TSan (5 repeats), including 40,000
  alternating thread migrations of one fiber and the guard-page fault test. Clang sanitizer
  runtimes were not installed in the environment used; the CI lanes use clang and are the
  first run with it.
- The adapter compiles with the CI audit flags (`-march=x86-64-v2`), passes the ISA check with
  no IFUNC, and the external definition baseline rises from 43 to 48.
- In the real-runtime link audit, all five `plat_fiber_*` symbols moved to *adapter-satisfied*.
  Still unresolved: the four `plat_intr_*`, `plat_yield`, the thread-accounting set, and the
  rest listed in [RUNTIME-LINK-GAP](RUNTIME-LINK-GAP.md).
- Informational only: about 14–17 ns per switch on the development host. This says nothing
  about Jaguar.

**Not proven.** The adapter is not added to any PS4 target and has not been compiled with the
SDK or kit. No hardware run. No guest `InitializeFiber` / `SwitchToFiber` workload, because no
runtime executable exists yet. No performance claim for the console.

## 8. Next steps

1. Implement the small P-set (`plat_yield`, priority, `plat_thread_id`, CPU-time stubs that
   return "unknown") so the object audit's missing set shrinks and `kernel.c` links further.
2. Add `fiber_contract` to the PS4 build list, compile with the kit, run it on the console, and
   record R1–R3.
3. Decide the host-stack policy (R1) before any guest fiber is created.
4. Implement `plat_intr_*` last, after I6 is answered, and run with `TOTK_ASYNC_PREEMPT=2` first.
