# Core runtime bring-up work in progress

The requested scope is native guest-memory commit/write tracking, migratable
fibers, asynchronous interruption and PS4 thread CPU accounting. None may be
labeled console-verified without execution on PS4. No deployment is authorized.

## Implemented candidate boundaries

- Native CPU accounting: pthread CPU-clock registration keyed by real thread ID,
  lifetime-gated cross-thread queries and exit retirement. Unknown returns zero.
  Contract plus real SDK executable/EBOOT build; awaiting hosted and hardware
  execution. See `THREAD-IDENTITY.md`.
- Experimental SysV fiber switches: original assembly preserves callee-saved
  GPRs, stack, MXCSR and x87 control. No TLS base is transferred. Native thread
  state is queried anew after migration. Owned stacks have inaccessible guards
  and a bounded 64 MiB maximum. ASan switch hooks are present. A two-worker
  migration contract alternates a single fiber 2,000 times and checks stack/FP
  preservation and native identity. Both SDK EBOOT and hosted builds compile.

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

No native VM/write-watch or asynchronous interruption backend is implemented by
the accounting/fiber candidate. This document is a work ledger, not completion.
