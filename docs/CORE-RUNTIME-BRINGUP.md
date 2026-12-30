# Core runtime bring-up work in progress

The requested scope is native guest-memory commit/write tracking, migratable
fibers, asynchronous interruption and PS4 thread CPU accounting. None may be
labeled console-verified without execution on PS4. No deployment is authorized.

## Implemented candidate boundaries

- Native CPU accounting: pthread CPU-clock registration keyed by real thread ID,
  lifetime-gated cross-thread queries and exit retirement. Unknown returns zero.
   Contract plus real SDK executable/EBOOT build; hosted matrix passed, awaiting
   hardware execution. See `THREAD-IDENTITY.md`.
- Experimental SysV fiber switches: original assembly preserves callee-saved
  GPRs, stack, MXCSR and x87 control. No TLS base is transferred. Native thread
  state is queried anew after migration. Owned stacks have inaccessible guards
  and a 64 MiB console limit. The [pinned kernel test](RUNTIME-DISPATCH.md#hosted-kernel)
  needs a 256 MiB Linux reservation with 64 KiB initially writable. ASan switch hooks are present. A two-worker
  migration contract alternates a single fiber 2,000 times and checks stack/FP
  preservation and native identity. Both SDK EBOOT and hosted builds compile.
- Hosted fiber/accounting matrix passed at `78f2654`, optimization 0/2/3 with
  ASan/UBSan and 20 repetitions per lane:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49123220356 .
  This totals 120,000 cross-thread fiber resumptions, not console execution.
- Signal ABI probe captures native RIP/RSP on an alternate signal stack and
  restores the previous action/stack. PS4 context offsets are compile-asserted
  against the installed kit overlay. Hosted and SDK EBOOT builds pass; hardware
  context contents remain unverified.
- Experimental interruption candidate uses a dedicated SIGUSR2 handshake with
  lock-free state transitions, cancellation on stop timeout, resume acknowledgement
  and duplicate-operation rejection. It refuses an already-owned signal. The
  test checks 100 stable stops, blocked delivery timeout and late delivery. SDK
  EBOOT builds pass. The four-contract ASan/UBSan matrix passed at `0d08276`,
  optimization 0/2/3, 20 repetitions each:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49123983530 .
- The signal probe now measures machine RSP rather than an address-taken local,
  which ASan may move to its fake stack. Sanitizer instrumentation remains on;
  both handler-stack and interrupted-stack assertions remain enforced.
- A subsequent interruption hardening adds an exclusive capture state before
  writing context, closing timeout cancellation/re-request payload races. A
  controlled assembly fixture tests redirection between matching untouched SysV
  frames, and a foreign-signal test checks ownership refusal. SDK and hosted
  validation of these additions are recorded separately; they do not validate
  arbitrary production redirection targets.
- Capture-state and controlled-redirection matrix passed at `2ce1a64`, with
  ASan/UBSan at optimization 0/2/3, 20 repetitions each:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49124190664 .
  The original O0 signal failure is no longer reproduced with machine-RSP
  measurement. An ASan fake-stack local was a plausible cause, not conclusively
  established by the old silent failure; new probes retain both measurements.
- Fiber ABI fixture now explicitly seeds/checks RBX, RBP and R12-R15 over real
  suspension and migration, with independent x87 rounding-control checks in the
  fiber and both native threads. SDK EBOOT build passes; hosted ASan/UBSan
  optimization 0/2/3 matrix passed at `c6a1066`, 20 repetitions each:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49124412768 .

The signal handshake now installs a guarded 64 KiB alternate stack per handle,
saves the previous stack and restores it on owning-thread release or thread exit
using a pthread-key destructor. External free refuses a still-attached target;
callers must join before external release and exclude stop/resume during teardown.
Self-release/re-registration and restoration of an existing stack are tested.
SDK EBOOT build passes; hosted ASan/UBSan optimization 0/2/3 matrix passed at
`c345295`, 20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49124627863 .
It still retains its process-wide handler, does not support multiple controllers,
and requires caller-coordinated target lifetime. These are explicit integration
gaps, not a complete asynchronous interruption implementation.

The fiber contract additionally registers interruption handles on both migrating
owners and stops/resumes each owner 100 times before allowing teardown. This is
a native-owner coexistence test, not proof that every capture occurs inside a
fiber or inside the assembly switch, and does not test redirection during a
switch. Hosted ASan/UBSan optimization 0/2/3 matrix passed at `2b52b19`,
20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49124837153 .
That matrix includes 120,000 migrations and 12,000 native-owner stop/resumes.

The fiber candidate stays in `src/experimental/`, out of the production adapter
archive/API coverage count. A new stack-growth candidate commits only the top
64 KiB initially, expanding through a separately owned alternate-stack fault
router in 64 KiB chunks. Both guards remain inaccessible. A real assembly stack
probe plus recursive frame checks exercise growth without depending on ASan
fake-stack placement. SDK EBOOT build passes; hosted growth ASan/UBSan matrix
passed at `6b9b03f`, optimization 0/2/3, 20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49126840577 .
Hosted guard/lifecycle child controls additionally passed at `864910b`,
ASan/UBSan optimization 0/2/3, 20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49127776268 .
Concurrent execution/free of one fiber is forbidden and excluded by the caller.
TSan fiber annotation support and asynchronous interruption interactions remain
open; do not enable the guest scheduler on this candidate.

## Still required

1. Extend the passing optimization 0/2/3 ASan migration matrix with explicit ABI
   register and guard/failure controls. Then define reviewed growth and TSan support.
2. Native guest mappings must reserve exact addresses without replacing foreign
   mappings, commit/decommit with zero-on-recommit, query state and retain direct
   pointer semantics. Resolve the 4 KiB guest/16 KiB native permission mismatch
   explicitly. Checked-copy laboratory memory is not this implementation.
   `NATIVE-VM-DESIGN-GATE.md` explains the incompatible two-page case and the
   material architecture decision required before native implementation.
3. Write tracking must observe arbitrary native stores and define reset/race and
   overflow semantics. No memcpy-only or checksum approximation is substituted.
4. Interruption needs verified PS4 signal-context register layout, ownership of
   its signal/alternate stack and a cancellation-safe stop/resume handshake.
   SDK declarations of suspend/resume have untyped signatures and are not enough
   to safely adopt them. Blocked threads, late signals, redirection failure,
   timeouts and handle destruction require tests before kernel integration.
5. Run original asset-free contracts on console with bounded lifetime/watchdogs,
   record artifacts, then integrate production kernel/VM. Packaging/deployment
   and SDK provisioning require separate authorization.

An explicit native 16 KiB API is now implemented as a separate experimental
candidate: see `NATIVE-VM16.md`. It is not the pinned 4 KiB backend and requires
quiescent reset/mutation epochs. The expanded seven-contract ASan/UBSan matrix
passed at `e142699`, optimization 0/2/3 with 20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49126289645 .
Interruption, fibers and VM16 remain isolated candidates, not production kernel
services. This document is a work ledger, not completion of the requested scope.

## Latest validation caveat

The batched-reset matrix at `e430947` passed O0/O2 but O3 aborted in the existing
interruption contract without a stage diagnostic. All VM16, epoch, growth,
guard, accounting and signal cases passed. The interruption contract had required
every valid stop request to succeed, despite its documented timeout result when
the target is not scheduled. Tests now use bounded one-second retry windows for
eventual-stop assertions, retain the intentional blocked-signal timeout check and
print failure line numbers. The backend's 10 ms timeout is unchanged. Scheduling
is a plausible cause of that silent failure, not a proven diagnosis; further
matrix/stress results must be retained rather than deleting the failed evidence.

Bounded eventual-stop tests and exact nine-contract evidence passed at `436a41d`,
ASan/UBSan optimization 0/2/3, 20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49128400568 .

The next interruption hardening binds one controlling native thread per handle
under an exclusive preparation state and claims resume before publishing its
redirect payload. A competing controller is tested while a target is stopped.
This rejects unsupported ownership instead of allowing racing resume writers.
SDK builds pass; hosted validation pending. Process signal restoration remains
open because pending cancelled signals must not be released to SIG_DFL.

The combined fiber contract now shares an explicit fault router between current
fiber growth and VM16 first-write tracking. A migrating fiber updates two native
watched pages while native-owner interruption proceeds; after join the values
and exactly two first-write faults are checked. It does not perform reset during
live migration or redirect a suspended assembly switch. SDK EBOOT build passes;
hosted combined validation pending. Accounting additionally churns 64 exiting
targets against two observers to stress lifetime-gated clock retirement.

Combined VM16/fiber growth/migration/interruption and 64-target retirement passed
at `aab9fc3`, O0/O2/O3 ASan/UBSan, 20 repetitions per contract:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49128848713 .
Synchronization-only epochs (four writers/two coordinators, 1,000 checkpoints)
and retirement passed O2 ThreadSanitizer, 20 repetitions, at `3bc3ef9`:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49129097176 .
TSan does not cover signal handlers, fiber switches or the VM fault path.

Epoch admission closure/publication and five invalid-lifecycle controls passed
at `000669a`: TSan for normal synchronization and ASan/UBSan child controls,
20 repetitions each:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49129702479 .

At `7ad73b3`, the 5,000-layout occupancy oracle and expanded core hashes passed
O0/O2/O3 ASan/UBSan, 20 repetitions:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49130505300 .
The separate race/lifecycle evidence recorder also passed with exact coverage,
clean pinned/source revisions and input/binary hashes:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49130505204 .

Final mixed mapping/byte-range IO preparation model and bounded cache-invalidation
transaction passed at `d284a19`, exact twelve-contract O0/O2/O3 ASan/UBSan,
20 repetitions each (720 passing executions):
https://github.com/the-drk/totk-ps4-lab/actions/runs/49131052065 .
See `NATIVE-PERFORMANCE-CHECKPOINT.md` for interval outcome and remaining gates.

## Fiber TSan and async native IO follow-up

`src/experimental/fiber_posix.c` now includes ThreadSanitizer fiber lifecycle
and switch annotations (`__tsan_get_current_fiber`, `__tsan_create_fiber`,
`__tsan_switch_to_fiber`, `__tsan_destroy_fiber`) guarded by sanitizer feature
macros, leaving ASan fiber hooks and the assembly context layout unchanged.
`tests/fiber_tsan_contract.c` exercises 2,000 cross-thread fiber migrations with
non-atomic shared-payload handoffs across switches, plus callee-saved GPR,
stack, MXCSR and x87 control preservation, without intentional `SIGSEGV` or
`SIGUSR2` handlers. TSan still does not cover fault-driven stack growth or
signal interruption handlers, and the guest scheduler remains disabled.

`core-races.yml` and `tools/race_evidence.py` now expand from two to five TSan
contracts (`vm_epoch_contract`, `thread_identity_contract`, `fiber_tsan_contract`,
`native_dispatch16_contract` and `native_io_queue16_contract`), alongside
`core-runtime.yml` (19 ASan/UBSan core contracts). Local Clang Jaguar builds,
GCC TSan 20x repetitions, Clang static analysis and GCC ASan/UBSan O0/O2/O3
checks verify these changes on a capable Linux host; hosted GitHub Actions and
PS4 console validation remain separate gates.

## Protected-write patch transaction follow-up

`src/experimental/native_patch16.{h,c}` closes the experimental protected-write
transaction gate for `runtime/cheats.c`-style multi-span patching under
`LabVmEpoch`, validated by `tests/native_patch16_contract.c` and
`tests/native_patch16_failure_contract.c` (expanding `core-runtime.yml` and
`tools/core_evidence.py` to 21 contracts, `core-races.yml` and
`tools/race_evidence.py` to 6 TSan contracts, and `native-consumer-analysis.yml`
to 4 analyzed consumer units). Alongside this, `upstream_runtime_fs_host_contract`
links unmodified `refs/pc-recomp/runtime/fs_host.c`, `hostfn.c`, and
`dispatch.c` with production `src/platform/*.c` adapters (see `RUNTIME-FS-HOST.md`).
Local Linux Clang, GCC TSan 20x, GCC ASan/UBSan O0/O2/O3, and `clang --analyze`
verify these additions; hosted CI and PS4 hardware validation remain separate gates.

