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
  and a bounded 64 MiB maximum. ASan switch hooks are present. A two-worker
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

The signal handshake currently uses the thread's existing alternate stack when
one is installed, otherwise its native stack. It does not own/install an alternate
stack per handle, restore its process-wide handler, support multiple controllers,
or safely free a running target externally. These are explicit integration gaps,
not a complete asynchronous interruption implementation.

The fiber candidate stays in `src/experimental/`, out of the production adapter
archive/API coverage count. Stacks currently become RW at allocation, not as they
grow: **this does not satisfy the pinned grow-on-demand stack contract yet**.
Concurrent execution/free of one fiber is forbidden and excluded by the caller.
TSan fiber annotation support and asynchronous interruption interactions remain
open; do not enable the guest scheduler on this candidate.

## Still required

1. Validate migration at optimization levels 0/2/3 and with ASan; add ABI register
   and guard/failure controls. Then define reviewed growth and TSan support.
2. Native guest mappings must reserve exact addresses without replacing foreign
   mappings, commit/decommit with zero-on-recommit, query state and retain direct
   pointer semantics. Resolve the 4 KiB guest/16 KiB native permission mismatch
   explicitly. Checked-copy laboratory memory is not this implementation.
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

No native VM/write-watch backend is implemented. Interruption and fibers remain
isolated candidates, not production kernel services. This document is a work
ledger, not completion of the requested scope.
