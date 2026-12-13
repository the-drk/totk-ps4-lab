# Native runtime performance checkpoint — 2026-12-13

Recomp Platform Lab remains an asset-free integration laboratory, not a playable
game port. Work in this interval selected explicit native-page development rather
than instruction emulation and preserved the pinned PC runtime and external kit.

## Implemented candidates

- Explicit 16 KiB reservations, commit/protection/state and zero-on-recommit.
  Collision-safe exact-address attempts never replace foreign mappings.
- First-write tracking of ordinary, atomic, same-value and cross-page SIMD
  stores; packed lock-free dirty words skip clean regions.
- Contiguous reset batching, sorted capacity-bounded reports, explicit task
  quiescence and completion-scoped IO buffer preparation.
- Guarded grow-on-fault fiber stacks, migration/ABI preservation checks, shared
  VM/growth fault routing and native-owner interruption controls.
- Controller-owned interruption handshake states and CPU-clock retirement stress.
- Native-page layout rejection and conservative logical cache invalidation
  helpers, with independent randomized models and a bounded-report transaction.

These are `src/experimental/` candidates. The production adapter baseline remains
separate; adding tests does not count experimental functions as production API
coverage. No pinned guest-memory interface has silently acquired broader pages.

## Measured result

Same hosted Linux runner, same source with only reset batching selected, five
alternating-order samples per variant: fully dirty 64 MiB reset median **13.9 ms
single-page versus 438 us batched** (~31.7x for this operation). Sparse isolated
resets were essentially unchanged/slightly slower. See `NATIVE-VM16.md` for all
four cases and raw artifact link. This is not PS4 performance, frame timing or
FPS evidence, and first-write fault cost remains significant.

## Verification retained

- O0/O2/O3 ASan/UBSan repeated hosted contracts with exact coverage, clean pinned
  revision, source and binary hashes. The core suite expanded to twelve contracts.
- O2 TSan for task admission/coordinator publication and native clock lifetime;
  separate ASan/UBSan invalid epoch lifecycle child controls.
- 3,000 mixed VM operations, 5,000 layout occupancy cases, 5,000 conservative
  dirty-expansion cases, actual CPU permission rejection, injected failures and
  bounded overflow handling.
- SDK executable/EBOOT/segment gates for native VM/epoch/benchmark/layout/dirty
  helpers, fibers, interruption and accounting. Build success is not execution.
- 53 local Python tooling tests, path guard and staged content/diff checks.

Per-revision run links and limitations are in `CORE-RUNTIME-BRINGUP.md` and
`NATIVE-VM16.md`. The historical silent O3 interruption failure remains recorded;
later passing matrices do not prove its cause.

Final implementation checkpoint `d284a19`: twelve contracts × twenty repetitions
× three optimization levels, all passed (720 successful contract executions):
https://github.com/the-drk/totk-ps4-lab/actions/runs/49131052065 .
Latest exact race/lifecycle evidence:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49130505204 .

## Branch review follow-up

Reviewed `fix/tsan-native-page-races` (`33a70c3`) and `feature/fiber-contract`
(`80bef7d`), preserving their histories. `BRANCH-REVIEW.md` records component-level
decisions. Adopted ordinary-page-only dispatcher TSan execution with explicit
unresolved native-page segfault coverage, retaining native-page ASan/UBSan lanes.
Added a hardened informational whole-runtime Jaguar compile census; did not
import permissive memory widening, older fiber stacks, or console stubs.
Local tooling coverage is now 57 tests; this is not new console evidence.

Follow-up `fd1750e` added synthetic native-page dispatch patch transactions with
full-call reader leases and a sealed-neighbor hardware fault control. O0/O2/O3
ASan/UBSan passed thirteen contracts × twenty repetitions (780 executions):
https://github.com/the-drk/totk-ps4-lab/actions/runs/49147725128 .
SDK EBOOT/segment gates passed for the dispatch contract. All eight triggered
hosted workflows passed at that revision. This remains an isolated consumer
contract, not an integration of pinned `rt_dispatch_reroute` or console evidence.

## Remaining gates

1. Integrate an explicit native-aware consumer fork: loader/layout, guest memory,
   dispatch patch transactions, IO and renderer cache invalidation. The audit is
   `NATIVE-VM-CONSUMERS.md`; isolated helpers are not this integration.
2. Verify native exact guest reservations, sparse multi-GiB backing and kernel
   write/protection behavior on PS4. Host headers and wrappers are insufficient.
3. Verify signal context, handler-time protection changes, alternate-stack/crash
   ownership and asynchronous captures around assembly fiber switches on PS4.
4. Resolve full-link external dependencies and generated-layout availability
   without importing game-derived files into tracked source.
5. Only after independent hardware gates: original bounded console diagnostics,
   then real workload profiling. No deployment is authorized by these tests.

No SDK installation, kit modification, package upload, release publication,
console deployment, console execution, game boot or FPS measurement occurred.
