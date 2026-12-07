# Guest scheduler and fiber contract

Written 2026-12-07 against pinned `pc-recomp` `a08476d1d70f9b88148bf60b630d14201d849fcb`
(`runtime/kernel.c`, `runtime/platform/platform.h`, `runtime/platform/linux.c`).
Status: section **F (fibers)** and most of section **P (yield, thread identity,
priority as a hint, CPU time as "unknown", process id, usable CPUs)** are implemented and
tested on a host; section **I (interruption)** is implemented for a Linux x86-64 host
(`src/platform/intr_posix.c`) and is a stub on the console build (`plat_intr_self` returns NULL, so
the runtime skips asynchronous preemption for that thread); thread/process affinity is
specification only. Nothing here has run on a PS4. See [section 7](#7-what-this-does-and-does-not-prove).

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
| `plat_thread_priority`, `_set_priority`, `_priority_get` | Seven Windows-style levels; the audio and render threads ask for the highest, background workers for below normal. | Mapped to nice values, silently skipped when the process could not raise them again. | **Implemented as a no-op hint** (P1) |
| `plat_yield` | Core hand-off when a spinner has waited past its threshold, and the wait loops of the Vulkan job queue. | `sched_yield` | **Implemented** (`sched_yield`) |
| `plat_thread_id`, `plat_thread_cpu_ns`, `plat_thread_cycles(_forget)` | Thread identity (the kernel treats 0 as "no thread"), per-thread accounting for scheduler traces. | `gettid`, `/proc` | **Implemented**; CPU time reports "unknown" |
| `plat_cpu_usable`, `plat_process_id` | Usable-CPU count (thread pools, and the thresholds that switch wait-spinning on at 6 or more CPUs) and unique temporary file names. | affinity mask / `getpid` | **Implemented** (P6, P7) |
| `plat_thread_affinity`, `plat_process_affinity`, `plat_cpu_count`, `plat_cpu_cores` | Core pinning and topology. | `sched_*` | Not implemented; no audited object needs them yet |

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

## 4. Interruption contract (I): host implementation, console stub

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

## 5. Priority, yield, identity, accounting (P)

Implementation: `src/platform/sched_posix.c`. Tests: `tests/sched_contract.c`. The tests state
the contract, not this implementation, so an adapter that later applies priorities or reports
real CPU time must still pass them.

- **P1 Priority is a hint.** Seven levels. An implementation may skip a change it could not
  undo; upstream's Linux backend does exactly that, and the guest scheduler is virtual. The lab
  adapter applies nothing and `plat_thread_priority_get` reports the one level in force
  (normal), so a runtime that saves a level with `_get` and restores it with the setter
  round-trips. It never reports a level that is not in force. Applying real levels needs the
  Orbis scheduling API verified first (R7).
- **P2 Yield.** `plat_yield` gives the rest of the slice to another ready thread and may return
  at once. It is not a no-op: the runtime also uses it inside wait loops.
- **P3 Affinity.** Specification only: masks are bit n = processor n, return the previous mask,
  0 on failure. The three guest cores are independent of host cores; the host needs more threads
  (render, audio, I/O, workers) than three.
- **P4 CPU time.** `plat_thread_cpu_ns` and `plat_thread_cycles` return 0 for "unknown" and a
  value never decreases for the same thread. The adapter returns 0 and never derives a value
  from wall-clock time. Reading `kern_chain_cpu`, a runtime that gets 0 cycles runs its 50 ms
  calibration spin once on the calling (render) thread and then reports unknown for good.
- **P6 Usable CPUs.** `plat_cpu_usable` is at least 1, stable across calls, and never more than
  the process can run on. It is behavioural: upstream enables the kernel wait-spin and the
  recorder spin at 6 or more, and sizes the ASTC pool as it minus 2. On a host it is the
  affinity mask; elsewhere it is the online count, which may exceed what a game may use (R8).
  `TOTK_LAB_USABLE_CPU_CAP` clamps it at build time and never raises it.
- **P7 Process id.** `plat_process_id` is non-zero and stable; it is used in unique temporary
  file names, so it is the OS process id.
- **P5 Thread identity.** `plat_thread_id` is non-zero, stable for the life of the thread, and
  distinct among threads alive at the same time. It is a lab counter, not an OS thread id, so it
  must not be passed to an OS API. It is per thread, not per fiber (F6).

## 6. Open risks, none verified on hardware

| # | Risk | What is needed |
|---|---|---|
| R1 | Upstream reserves **256 MiB per guest thread and per guest fiber**, up to 1024 fibers. That is only workable with lazy commit and a large address space. Whether Orbis maps anonymous memory lazily, and what the address-space and direct-memory limits allow, is unknown. The lab adapter takes the size as a parameter, but `kernel.c` hard-codes it, so changing it means a patched fork or an override. | Probe on the console; decide between a fork and a smaller reservation. |
| R2 | The guard is one 16 KiB granule, not upstream's 4 KiB. Whether Orbis `mprotect` honours `PROT_NONE` at that granule is unverified. | `fiber_contract` on the console. |
| R3 | `fiber_posix.c` is the first lab code to use `__thread`. Support under the kit and OpenOrbis is unverified. | Build and run; fall back to `pthread_getspecific`. |
| R4 | `MAP_NORESERVE` and `MAP_STACK` are used only where defined. | Same. |
| R5 | Signal-based interruption versus the kit's crash infrastructure (I5). | Design before I1–I6. |
| R6 | Userspace CET shadow stacks (opt-in on Linux hosts) would fault on manual stack switching. Not applicable to the console. | None. |
| R7 | Priority is not applied (P1). Requests by upstream for the audio and render threads to run at the highest level are ignored, so frame pacing may differ from a host where they take effect. The effect on the console is unknown. | Verify the Orbis scheduling API on the kit, then map the seven levels and test for starvation. |
| R8 | The console OS may report more online CPUs than a game may use. An over-count would switch the upstream wait-spin on for cores the guest threads cannot actually have, and over-size the ASTC pool. The lab adapter cannot know the number. | Run `sched_contract` on the console, record `usable CPUs reported`, then set `TOTK_LAB_USABLE_CPU_CAP` in the kit build. |

## 7. What this does and does not prove

**Evidence gathered (host, 2026-12-07).**

- `fiber_contract` and `fiber_failure_contract` pass with clang 18 and gcc 13 at `-O0`, `-O1`,
  `-O2`, `-O3` and `-Os`.
- They pass under gcc ASan+UBSan (10 repeats) and TSan (5 repeats), including 40,000
  alternating thread migrations of one fiber and the guard-page fault test. Clang sanitizer
  runtimes were not installed in the environment used; the CI lanes use clang and are the
  first run with it.
- `sched_contract` passes the same way (clang and gcc at `-O0`, `-O2`, `-O3`, `-Os`; gcc ASan+UBSan
  10 repeats; TSan 5 repeats).
- Both adapters compile with the CI audit flags (`-march=x86-64-v2`), pass the ISA check with
  no IFUNC, and the external definition baseline rises from 43 to 58 (15 more: 5 fiber, 10
  scheduling).
- In the real-runtime link audit, the five `plat_fiber_*` symbols and the scheduling set moved
  to *adapter-satisfied*. Interruption is host-implemented (see section 4) so nothing in the audited set is unresolved; the rest are listed in [RUNTIME-LINK-GAP](RUNTIME-LINK-GAP.md).
- Informational only: about 14–17 ns per switch on the development host. This says nothing
  about Jaguar.

**Not proven.** Neither adapter is added to any PS4 target or has been compiled with the
SDK or kit. No hardware run. No guest `InitializeFiber` / `SwitchToFiber` workload, because no
runtime executable exists yet. No performance claim for the console.

## 8. Next steps

1. Build them with the kit (`TOTK_LAB_SCHED=1 scripts/build-adapters.sh`, wired but never run
   against the real kit), run them on the console following
   [the bring-up runbook](PS4-BRINGUP-RUNBOOK.md), and record R1–R3 and R7.
2. Decide the host-stack policy (R1) before any guest fiber is created.
3. Implement the remaining gaps the object audit lists (module information, then affinity and
   topology when an audited object needs them) so `kernel.c` links further.
4. `plat_intr_*` is implemented on the host and tested (stop, resume, redirect through a stack-free
   landing, timeout with a masked signal, stale signals, handle recycling; `tests/intr_contract.c`).
   The console build reports no handle. Do not enable a real console implementation until I6 is
   answered on the kit; until then run with `TOTK_ASYNC_PREEMPT=2`, or accept the runtime's one log
   line per thread ("no interruption handle") with preemption left to checkpoints.
