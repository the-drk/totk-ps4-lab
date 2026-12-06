# Instrumented memory tracking and exclusives

This increment extends only `lab_guest_memory`, not the upstream platform VM,
raw-pointer CPU helpers, renderer or guest kernel. Every tracked access must pass
through this checked, offset-addressed laboratory API. Direct host writes bypass
all guarantees and no backing pointer is exposed by this API.

## Dirty snapshots

Each successful checked write marks every touched 4 KiB page dirty. Crossing
writes validate the complete range before any mutation or dirty marking.
Successful compare-exchanges and exclusive stores also mark their page, including
same-value stores. Failed CAS, rejected writes, reads and permission changes do
not mark bytes dirty. A snapshot copies one byte per page under the same lock as
accesses; optionally it clears the tracking interval atomically. An undersized
output or invalid clear argument fails without copying or clearing state.

This is software bookkeeping, not kernel write tracking, GPU visibility, cache
coherency, a fault handler, persistent snapshots or a renderer upload pipeline.
The caller must provide valid output storage of the advertised capacity.

## Checked 64-bit operations

Naturally aligned 64-bit loads and compare-exchanges use explicit little-endian
byte encoding, serialized under the region mutex with checked copies and
permissions. CAS requires read/write permission, returns the observed value on
mismatch and leaves outputs untouched on invalid/inaccessible requests. The
global per-region lock is a correctness prototype, not a performance design.

Exclusive loads record a caller-owned monitor with region identity, lifetime
epoch, byte offset and a 4 KiB page generation. Every successful write touching
that page advances its generation, even when bytes do not change. Permission
updates also advance generation. Stores consume the monitor on every attempt;
valid requests report success/failure separately from permission/range errors.
The region epoch prevents a stale monitor from becoming valid when allocator
addresses are reused. Generation/epoch exhaustion aborts instead of wrapping.
Monitor structs must be initialized before first store and owned by one caller;
they must not be fabricated or shared concurrently. Caller output buffers must
not overlap one another, private backing or monitor storage.

This detects ABA from instrumented writes, unlike the pinned `cpu.h` value-only
monitor. It is **not an ARM exclusive-monitor conformance implementation**:
4 KiB is a conservative software invalidation unit, all accesses take a mutex,
and asynchronous preemption, thread migration, signal/context changes and native
atomic ordering across arbitrary direct memory are not modeled. It cannot be
substituted into lifted code without an explicit instrumented-memory design.

## Tests and integration

The standalone `memory_tracking_contract` and aggregate diagnostic cover dirty
snapshots, crossing-page failure behavior, byte order, CAS outputs, consumed
monitors, ABA, same-value stores, same-page interference, other-page independence,
permission changes and stale lifetime monitors. Four adapter threads run 4000
exclusive-loop increments with bounded retry counts. A separate deterministic
10,000-operation oracle compares copies, permissions, snapshots and CAS against
an independent byte-array model and checks the final full backing contents.

The aggregate diagnostic now has ten suites and schema 3; earlier journals do
not prove these tests ran. The PS4 build manifest covers ten synthetic targets.
Hosted ASan/UBSan and TSan repeat both the standalone and aggregate tests. The
35 upstream platform-symbol baseline remains unchanged because all new APIs
are explicitly laboratory-only.
