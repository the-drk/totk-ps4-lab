# Remote branch review — 2026-12-13

Both remote branches were fetched and reviewed without altering their histories.
This is an asset-free integration laboratory, not a playable port.

## `fix/tsan-native-page-races` — `33a70c3`

Adapt the narrower execution regex, not the asserted diagnosis. Main run
https://github.com/the-drk/totk-ps4-lab/actions/runs/49130923053 recorded six silent
segfaults in the wrapped dispatcher/hostfn native-page profiles. All six ordinary
profiles passed ten repetitions. Branch run
https://github.com/the-drk/totk-ps4-lab/actions/runs/49133771967 passed with only the
ordinary profiles selected for TSan. This supports separating coverage, not a
claim that a race or sanitizer incompatibility has been diagnosed or fixed.

`--wrap=sysconf/mmap` rewrites executable link references; it does not establish
process-wide interception of calls from shared libraries. No crash stack or
minimal reproduction establishes the cause. Keep all native-page profiles in
the unsanitized and ASan/UBSan O0/O2/O3 matrix. Native-page **TSan execution remains
excluded and unverified**, even though its targets still compile in that job.

## `feature/fiber-contract` — `80bef7d` (11 unique commits)

Review decisions by component:

| Component | Decision and reason |
| --- | --- |
| Whole-runtime census | Adapt the useful inventory idea into `tools/runtime_census.py`; retain diagnostics, exact commands, source/header/object hashes and compiler identity. Require clean pinned references (including ignored inputs), empty output outside `refs/`, Jaguar flags and post-compile identity checks. Unit failures are informational first blockers, not completeness evidence. |
| Fiber implementation and tests | Do not replace current guarded-growth implementation with the older fully writable stack mapping. Its TSan fiber hooks are useful follow-up material, but migration and cross-thread switch semantics need isolated validation before adoption; they are not imported or claimed here. Existing register/FP-control/migration tests overlap current coverage. |
| Scheduling | Do not replace retirement-safe clock accounting with always-unknown CPU-time results. Identity/yield and priority policy overlap current adapters; usable-CPU fallback remains a console fact to verify, not authorization to enable wait-spin. |
| Memory | Reject permissive union of logical permissions within a native page and all-written sentinel reports as substitutes for explicit native ownership and tracked writes. Logical read-only state would not imply hardware write rejection. |
| Interruption | Do not import Linux-futex-only implementation or console NULL stubs as completeness. Its reusable handle/free-list ownership and request publication need independent lifecycle/race analysis. Current controller/preparation/capture states and signal ownership limitations remain explicit. |
| Filesystem | Read-only query coverage overlaps main. Defer write operations: no-replace rename fallback checks then replaces (TOCTOU); durability helper discards fsync errors; `PlatFile` layout is duplicated across translation units. A dedicated write-side contract and console failure evidence are required. |
| Wall clock / UTC / temp path | Potential small follow-up, not integrated: verify realtime conversion overflow and representable boundaries, and require a verified writable console path rather than accepting `/tmp` by default. |
| Process/loader | Do not import console unknown/error stubs as working loader discovery. Linux `/proc`, `dladdr`, child spawning and static argument-buffer behavior require separate concurrency, timeout and cleanup contracts. |
| Runbook / coverage baseline | Do not import broadened production counts or deployment instructions from an older branch. Current experimental/production separation and no-deployment rules remain authoritative. |

## Census scope

The census compiles every top-level `runtime/*.c` as a standalone Linux object
using `-march=btver2 -mno-avx2 -mno-fma`. No object is executed. Available installed
headers determine outcomes; missing generated files are never fabricated.
Raw logs expose the first error only; resolving one header may expose more.
Symbol presence in adapters does not prove behavioral compatibility or a full
link. This census is not an ISA audit or SDK build and does not replace the
existing selected-object compilation/partial-link regression gates.

## Verified adaptation evidence at `aa466a6`

- Dispatcher workflow passed all six O0/O2/O3 × unsanitized/ASan-UBSan lanes,
  exact 16-contract reports, fatal controls and ordinary-page TSan:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49134989886 .
  All six downloaded evidence reports identify the exact implementation revision.
- Broader bring-up passed platform sanitizers, thread TSan, CPU flags/atomic/SIMD,
  selected-object partial links, reference-negative controls and the census:
  https://github.com/the-drk/totk-ps4-lab/actions/runs/49134989779 .
- Hardened census: **120 sources, 55 compiled, 9 generated-header blockers,
  49 third-party-header blockers, 6 Windows-header blockers, 1 other compile
  error**. Reference pin was clean; tool/report records compiler and Jaguar flags.
  These are environment-specific first blockers, not additive dependency counts.
- The remaining compile error reproduced the branch's finding in `sha256.c`:
  Clang 18 rejects `__builtin_cpu_supports("sha")` at `sha256` selection.
  Its diagnostic log SHA-256 is
  `c840a69a5d5374db332e890ef0d4388be9ec4ede848b2ea1570c36a83a117687`.
  A portable-only Jaguar selection is a follow-up; no pinned source was changed.
- 57 local Python tooling tests, tracked-path guard and staged diff checks passed.
- Independent local Clang 18 census completed without executing Jaguar objects:
  52 compiled, 9 generated-header, 11 third-party-header, 41 other missing-header,
  6 Windows-header and 1 other compile error. Different installed include trees
  explain why these categories/counts must not be treated as universal. Local
  output is `/root/totk-ps4-lab-build/runtime-census-v2`; the interrupted v1 output
  was preserved rather than overwritten. Hosted results above are authoritative
  for that runner only.

Artifacts are retained locally under the approved temporary directory in
`branch-dispatch-49134989886` and `branch-census-49134989779`. No pinned reference
or external kit changes, SDK provisioning, console execution or deployment occurred.
