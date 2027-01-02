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
branch. A million-call musttail chain tests bounded stack behavior. This baseline
waits until all readers join before rerouting. The separate native-page
candidate below tests rerouting while readers are active.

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

## Native 16 KiB rerouting

The pinned dispatcher allocates a multiple of 64 KiB for its table but asks
for two 4 KiB protection changes on every reroute. The ordinary strict
16 KiB adapter continues to reject that request. The opt-in
`pinned_dispatch16` object directs only that translation unit's allocation,
protection and raw reroute symbols to `native_reroute16.c`. The original
reference files and general-purpose memory adapter remain unchanged.

The bridge owns the entire dispatch table for the process lifetime. The
runtime still builds its slots, checks function reachability and writes the
offsets. The public `rt_dispatch_reroute` processes one change.
`lab_reroute16_apply` accepts a batch with an expected old function per PC.

1. Sort a private copy of the changes. Close admission and wait for every
   active task. Reject stale entries, duplicates, misalignments, holes and
   host registrations in gaps between modules.
2. Compute slot offsets relative to the first guest function. Open each
   distinct 16 KiB table page once before writing any slot. A failed open
   closes all pages already opened.
3. Call the pinned rerouter for each entry. Its logical 4 KiB requests must
   match that slot's page and follow the RW then READ sequence. On an
   out-of-range function offset, restore earlier slots through the same
   rerouter. An incomplete protection sequence or failed rollback aborts.
4. Reseal all affected native pages before reopening admission. A failed
   reseal aborts while readers are still excluded.

### Task and scheduler contract

Call `hostfn_seal` or `rt_dispatch_init` once before worker startup. Enter
with `lab_reroute16_enter` once per outer task and call
`lab_reroute16_leave` after its last lookup or call. Nested calls and
resumed fibers keep the existing lease. No lookup result may be used for a
later task without a fresh lookup. Coordinators must hold no dispatch lease.
A worker that also resumes suspended tasks can use `lab_reroute16_try_enter`
to defer fresh work when admission closes. It still takes the gate mutex.

The composed contract uses separate dispatch and watched-data epochs.
Inside a dispatch task the filesystem wrappers acquire the data lease
through I/O completion. Do not wait for a dispatch change while holding
the data epoch closed. The integration depends on callers respecting these
boundaries. A production scheduler still needs to cover cancellation,
nonlocal exits and all dispatch entry points. Replacement code must remain
alive while callers can reach it.

### Hosted checks

`runtime_reroute16_contract` links the pinned dispatcher, host registry
and filesystem. A synthetic guest function writes a temporary file from a
sealed image page, then suspends inside `rt_call`. Two coordinators compete
to change the same five slots. After admission closes, a second native
thread resumes the fiber. It reads back across a watched page boundary,
checks nested calls against the old routes and releases the original lease.
Exactly one coordinator must win. The drain verifies twelve logical
invalidations for two destination pages and the separate byte count.
Four readers also exercise 200 batch changes in each dispatcher mode.

`runtime_reroute16_failure_contract` checks injected failures during
initial sealing, both page opens and both reseals. A pipe confirms the
intended failure was reached before checking the child's exit status.
Separate child stores verify neighboring and resealed pages reject writes.
These checks use host mappings. PS4 hardware and production plugin loading
remain unverified.

```bash
python3 tools/check_host_cpu.py
cmake -S . -B build/dispatch -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DTOTK_PC_SOURCE="$PWD/refs/pc-recomp" \
    -DCMAKE_C_FLAGS="-O2 -g -fno-omit-frame-pointer -fsanitize=address,undefined"
cmake --build build/dispatch --target runtime_reroute16_contract runtime_reroute16_failure_contract
ctest --test-dir build/dispatch -R '^upstream_runtime_reroute16_' --repeat until-fail:10 --output-on-failure
```

## Hosted kernel

Build with the same Clang configuration shown above.

```bash
cmake --build build/dispatch --target runtime_kernel16_contract runtime_kernel16_inherit_candidate \
    runtime_kernel16_integrated_candidate runtime_kernel16_integrated_serialized_candidate
ctest --test-dir build/dispatch -R '^upstream_runtime_kernel16_' --repeat until-fail:10 --output-on-failure
```

This Linux target links the pinned kernel, IPC dispatcher, filesystem,
host registry and indirect dispatcher in one executable. The
kernel provides the real checkpoint and virtual-core scheduling functions.
Each of the three modes launches one main guest thread and 38 workers in
total. Four rounds each block six workers on an event and queue three more
for a priority-ordered lock handoff. The last worker exits from a fiber.

- Check CPU availability and executable identity using the Linux scheduler,
  procfs and dynamic loader. Reject unknown addresses and short buffers.
- Exercise priority and mask changes, all three virtual cores, invalid
  operations, positive and zero timeouts, pending and in-flight cancellation,
  event broadcast, reset, join, handle retirement and reuse.
- A synthetic blocking registry call checks that it runs without a virtual
  core and returns to the assigned core. Stack sentinels and per-thread
  storage must survive waits. A fiber checks its CPU, TLS, native identity
  and stack bounds before a nonlocal exit. The main thread joins the guest
  tree before releasing its dispatch lease. A final reroute checks that
  admission can close again.
- The fixed 2 MiB experimental arena precommits whole native pages below
  2^39. It suballocates in 512-byte units with exact-size retirement,
  zero on reuse and peak accounting. A separate 1 MiB reservation is
  committed by the main-stack request. Teardown requires zero live slots
  and no held cores. Six simultaneous scratch spans retain distinct patterns
  while the guest workers wait. Tests cover collisions, exhaustion, overflow, interior
  release, wrong sizes, duplicate release and attempted live teardown.

Run `52826015279` failed one `-O3` lane in kernel mode 2. The fixtures
reserved `0x30000000` and `0x31000000`, inside the window where Linux can
randomize a non-PIE heap. A local repeat failed 13 of 3,000 runs. A temporary
map dump found the heap over the fixture in all 12 failures of a second
batch. The fixtures now use `0x60000000` and `0x61000000`; 3,000 runs in each
of the three modes passed. This says nothing about console address layout.

The first integration exposed two issues. The old 64 MiB fiber limit
rejected the pinned 256 MiB reservation. Linux now accepts that size with
64 KiB initially writable. Keep the 64 MiB console limit pending backing
measurements. LeakSanitizer then found 1,824 bytes across 38 conditions.
The [waiter lifetime fix](HOSTED-BRINGUP.md) removes per-condition heap
ownership. The shared wait queue lock still needs contention measurements.

The fixture checks CMIF and TIPC echo requests, service manager registration,
cloning and final close, and transfer-memory handle lifetime. It also writes
and commits a save through the pinned filesystem overrides, remounts it and
reads the payload into guest memory spanning native pages. A test wrapper
pauses the positional read until a second pinned guest thread on the same
virtual core completes its own IPC checks. A bounded wait exposes a failure
to release the core around the blocking call. Shutdown verifies that handles,
cores, and arena allocations retire before dispatch admission closes.

The restart contract seeds the profile under mode 0 and opens it in a
separate process under mode 2. It verifies committed bytes and that no
transaction entries remain. Layout, RomFS, loader, configuration, logging
and the SVC router are fixtures. The general SVC unit, production VM and
graphics are outside this executable. Asynchronous preemption stays off in the three modes.

### Priority inheritance when the code range check fails

The pinned `ap_init` turns off priority inheritance and preemption disable,
not only owner interruption, when its lifted-code range holds host code.
`patches/kernel-inherit-range-check.patch` carries upstream `b947314f`
(`kernel.c` only). The `inherit` contract adds `rt_svc` to the module list so
the check fails. A priority 40 lock owner and a priority 35 thread then share
a core while a priority 30 thread waits for the lock. The pinned source lets
the priority 35 thread run while the lock is held; the candidate does not.
This matters for a console build only if its link layout places host code
inside that range, which is unmeasured. Asynchronous preemption itself
remains untested.

### Integrated candidate runtime

`runtime_kernel16_integrated_candidate` links the hosted kernel with both
adopted patches, the inheritance fix and the combined save candidate.
`..._integrated_serialized_candidate` also uses the PS4 rename candidate.
Each runs the three modes, the two-process restart and the inheritance case.
The pinned targets stay as the baseline. These are Linux executables with
the fixtures listed above, not a console runtime link.

Both candidates now run an M5 synthetic startup test in the kernel process.
Before arena setup, the harness reads a RELR table and a data module through
the bounded RomFS index, requires a read-ahead hit, verifies both entries
against the fixture manifest, then relocates and seals a 16 KiB data image.
A required data import selects one byte through the relocated pointer.
The guest uses that byte as the shift in its save pattern. The image stays
mapped through thread teardown. Guest functions are still statically linked.

With `-DTOTK_LAB_HOST_ZSTD=ON`, the harness packages the two resources
in a single Zstandard frame, decodes it into a bounded read-only image
and copies out the bytes before indexing. This configuration also rejects
a truncated frame and an incorrect decoded length before profile setup.
The default build uses plain bytes and needs no Zstandard library.

From a hosted dispatch build with the pinned runtime configured, run

```sh
cmake --build build/dispatch --target runtime_kernel16_integrated_candidate runtime_kernel16_integrated_serialized_candidate
ctest --test-dir build/dispatch -R '^upstream_runtime_kernel16_integrated.*_loader$' --output-on-failure
```

For each executable, the driver seeds two separate profiles in mode 0.
The default module selects shift 8 and the alternate relocates to shift 7.
Fresh processes in modes 2 and 1 reopen each save. Python independently
checks all 16,437 bytes after every launch, transaction cleanup, IPC progress
and the 39-thread completion marker. Eight negative launches must return 64
with the expected rejection and leave an empty directory. They cover version,
build ID, stale generation, checksum, RELR target, pointer into zero-fill,
missing export and symbol kind. The manifest checks synthetic consistency
only. Hardware startup and executable module linking remain open.

The serialized candidate also runs the descriptor-size path verified by
the console rename probe. Its fault-profile restart test feeds incorrect
regular-file sizes through the host metadata calls and makes hard links
return ENOSYS. It commits an original file, adds a second file on the next
commit and requires an attempted hard link for the unchanged file. The copy
fallback must preserve the original bytes. A fresh runtime verifies both
files through the pinned overrides, including GetFileSize, while the
existing same-core IPC and blocking read contract runs. The driver also
checks that the previous generation remains in backup and the transaction
directory is empty. This is a hosted replay of the observed console
behavior. Save recovery still needs a console runtime test.

Two more cases terminate the hosted process during its second commit,
while both filesystem faults are active. The driver inspects the staged
bytes on disk before recovery and starts two independent readers under
dispatch modes 2 and 1.

| Interruption | State at exit | Expected after each restart |
| --- | --- | --- |
| Before the publication rename | Old save committed. Both files exist in `save-tx/new`. | Old save only. The added file is absent and no backup is created. |
| After the publication rename | Old save committed. Both files exist in `save-tx/ready-*`. | Both new-generation files are readable. The original generation is preserved byte-for-byte in backup. |

Each restart must empty the transaction directory. The post-rename
interruption follows a successful directory sync. These process-exit cases
exercise recovery with persisted host filesystem state. Console power-loss
durability is a separate gate.

The [session recovery tests](M9-M10-REHEARSAL.md#pinned-kernel-session-recovery)
exercise the same publication boundary while restoring and advancing
synthetic input, cursor and audio state across three dispatch modes.

## Hosted lazy thread-stack backing model

The PS4 reference platform layer asks the kit to back thread stacks of 32 MiB
or more lazily, 256 KiB at first, for 256 MiB guest thread requests. The
hosted `lazy_stack_contract` models this policy against the lab's 64 MiB console
stack limit. It admits a 64 MiB request with 256 KiB committed at first and
grows in 64 KiB chunks through the deepest touched address. Smaller requests
stay fully committed. A 256 MiB request is rejected under the 64 MiB limit and
admitted when the model limit is raised to 256 MiB. Invalid, unaligned,
out-of-range and released-stack uses are refused without changing committed
bytes.

The contract reports `PASS lazy stack contract: console_limit=67108864
initial=262144 threshold=33554432 lazy_64m=262144 lazy_touched=327680
eager_16m=16777216 rejected_256m=1`. This is a policy model only. It creates no
mappings, keeps the fiber stack path unchanged and does not measure console
backing or fault behavior.

## Hosted workflow

`runtime-dispatch.yml` uses Clang at `-O0/-O2/-O3`, each with and without ASan/UBSan.
Each lane repeats 55 contracts ten times, then runs the million-call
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
