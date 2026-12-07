# PS4 bring-up runbook: fibers and scheduling primitives

Scope: the opt-in `fiber_contract` and `sched_contract` EBOOTs. They are synthetic,
asset-free and **not console-tested**. This runbook says how to build them and what each
outcome tells us. It does not authorise packaging, signing or deployment; follow
`AGENTS.md` and your own kit procedures for running a binary on the console.

## Build (existing kit only)

    TOTK_LAB_SCHED=1 scripts/build-adapters.sh

This builds `ps4_sched_compile` (compile-only archive of the two adapters), then the two
EBOOT targets, and writes `ps4-sched-build-report.json` (hashes and undefined symbols). It
is separate from `TOTK_LAB_EBOOTS=1`, so a kit problem here cannot break the existing
twelve targets or their report. Nothing is installed, packaged or deployed.

The PS4 variant defines `TOTK_LAB_PS4=1`: the fork, signal and `sigaltstack` death tests in
`fiber_contract` are compiled out. Everything else is the same test as the host runs.

## Read the build result first

| Result | Meaning | Contract / risk |
|---|---|---|
| `ps4_sched_compile` fails on `__thread` | Thread-local storage is not usable under the kit. | R3: switch the adapters to `pthread_getspecific`; keep the same accessors. |
| Compile fails on `MAP_STACK` / `MAP_NORESERVE` | Expected to be guarded; report which line. | R4 |
| Link fails on `mmap`, `mprotect`, `munmap`, `sched_yield` | The kit lacks a call the adapter uses. | Record the exact symbol in `ps4-sched-build-report.json`'s undefined list. |
| Both EBOOTs build | Compiles and links only; says nothing about behaviour. | |

## Then the run, by what to look for

`sched_contract` first: it is small and fails fast. Expect `PASS scheduling primitives`.

`fiber_contract` prints one line per failure and a final `PASS` or `FAIL` line. Interpret:

| Observation | Meaning | Action |
|---|---|---|
| `FAIL ... deep_reached` / stack capacity | Usable stack is smaller than requested, or `mmap` of that size is refused. | R1. Record the largest size that works. |
| Fault with no output in `test_stack_capacity` or the guard test | The guard granule is not honoured, or `PROT_NONE` behaves differently. | R2. Record the page size the kit reports. |
| `fiber adapter: ...` abort message | A misuse check fired. | A real bug in either the test or the adapter. |
| Crash at the first `plat_fiber_switch` | Stack alignment, red zone or the register swap differ on Orbis. | Capture the faulting address and registers; do not guess. |
| Migration test hangs | A thread-local address was cached across a switch (F6), or thread creation failed. | Compare `plat_thread_id` values printed by a debug run. |
| `INFO usable CPUs reported: N` | What the console OS reports as online. Upstream turns wait-spinning on at 6 or more. | R8. Record N. If a game may use fewer, set `TOTK_LAB_USABLE_CPU_CAP` in the kit build before any runtime link. |
| `INFO host switch cost` | Informational only, and it is the first Jaguar timing. | Record it; it is not an acceptance criterion. |

Please record, in your own notes or a follow-up, for each outcome: kit version, console
firmware, the exact output, the largest working fiber stack size and the usable-CPU number. Without those the
result cannot be trusted or reproduced.

## What a pass does and does not show

A pass shows that the two adapters compile, link and behave on one console build for these
tests. It does **not** show that the guest scheduler works, that 256 MiB guest-thread stacks
are feasible (R1 needs the real size, not a test size), that interruption is possible (I6),
or any frame-pacing result (R7).

See [the scheduler and fiber contract](SCHEDULER-CONTRACT.md) for R1-R7 and the rules F1-F10 and P1-P5.
