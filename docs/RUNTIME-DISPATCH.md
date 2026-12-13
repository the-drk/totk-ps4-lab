# Executable pinned dispatcher laboratory

The host-only `runtime_dispatch_contract` and `runtime_dispatch_reject` targets
link the **unmodified pinned `runtime/dispatch.c`**, rather than a copied or
rewritten lookup algorithm. All functions registered as guest targets are
original synthetic fixtures; no generated game code or game data is involved.

## Production versus test-only dependencies

`src/platform/memory_alloc_posix.c` implements three real platform definitions:

- `plat_mem_alloc`: anonymous zero-filled read/write pages, rounded upward to the
  native page size with overflow checks. Allocations and their ownership registry
  live until process exit, matching the pinned API's lack of a free operation.
- `plat_mem_protect`: none/read/read-write transitions only, for a wholly owned
  range inside one recorded allocation. Address and length must already be
  native-page aligned. Unknown protection values, foreign mappings, zero lengths
  and overflowing/out-of-bounds ranges fail without changing permissions.
- `plat_commit_info`: reports the API's documented unknown sentinel (`-1`) for
  all available outputs. Mapped bytes are not misrepresented as commit charge.

The required adapter baseline becomes **52 definitions**. The backend joins the
compile-only PS4 archive source list but this is not an SDK or console validation
claim. It does not provide executable pages, fixed reservations, decommit,
direct-pointer guest VM, aliasing, write watch or GPU dirty tracking.

`tests/runtime_dispatch_support.c` supplies only explicit test fixtures: stderr
logging, a returning loading-window fatal sink, fixed configuration/AB values and
a checkpoint callback that clears a synthetic pending flag. It does **not**
implement a guest scheduler or preemption. It never enters the production
adapter archive or aggregate diagnostic target. The dispatcher's own fatal path
must still print its diagnostic and terminate with `_Exit(70)`.

## Executed contracts

The positive test registers two deliberately reversed synthetic modules, five
module functions and five host addresses. An independent address oracle covers
every byte around both module ranges, including holes, misalignments and gaps.
It verifies exact table statistics and module naming, configuration modes 0/1/2,
both AB branches, 80,000 concurrent dispatcher calls, and the pending-checkpoint
branch. A million-call musttail chain tests bounded stack behavior. Rerouting is
tested only after reader threads have joined, never against concurrent readers.

The parent runner launches each fatal control in a fresh process with a
15-second timeout and requires both exit 70 and a case-specific diagnostic.
Unexpected success, generic sanitizer crashes or timeouts cannot count as passes.

Native memory tests check zero pages, ownership and alignment rejection, adjacent
page independence and 256 concurrent allocations. Forked children reset SIGSEGV
and SIGBUS handlers before intentional denied accesses; the parent requires a
real native protection signal. The rest of the test remains sanitizer-enabled.
Separate linker-wrap controls inject allocator, page-query, mapping and protection
failures and verify metadata rollback and unchanged access after failed protection.
A modeled 16 KiB page query tests rejection of 4 KiB protection requests; it is
not a console-page execution test.

## Important console mismatch

The pinned dispatcher seals its table in 64 KiB units, which is compatible with
16 KiB page alignment in principle. However, `rt_dispatch_reroute` explicitly
requests **4 KiB** transitions. On a 16 KiB platform this backend must reject
them instead of broadening permissions to neighboring ranges. Hosted Linux
reroute success therefore does not establish console reroute support. Changing
that runtime policy needs a separately reviewed integration, not an edit to the
read-only reference.

## Hosted workflow

`runtime-dispatch.yml` uses Clang at `-O0/-O2/-O3`, each with and without ASan/UBSan.
Each lane repeats the executable suites ten times, then runs the million-call
chain with a 256 KiB native stack. A separate TSan lane tests dispatcher readers
without intentional fork/fault probes; static analysis checks the adapter.
Pinned source bytes remain unchanged. One source-specific warning exception
allows the reference SIMD header's intentional boolean bitwise operations;
original adapters and fixtures keep full `-Wall -Wextra -Werror`.

Retained evidence includes exact final JUnit coverage, per-case fatal controls,
compiler/CMake configuration, clean source/reference identities and executable
and selected input hashes. Repetition counts are workflow assertions; JUnit
retains final results rather than one entry per repetition. This is an executable
dispatcher slice, **not** a full runtime executable or game boot.
