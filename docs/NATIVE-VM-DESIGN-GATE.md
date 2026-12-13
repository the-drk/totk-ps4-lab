# Native guest VM: 4 KiB contract versus 16 KiB protection

## Required observable behavior

The pinned platform interface requires exact-address reservations below 2^39,
4 KiB commit/decommit/protection, direct native pointer access and write tracking
of arbitrary stores. `plat_mem_written` reports addresses in ascending order and
resets only reported pages, not unreported overflow entries. Recommit must expose
zero bytes, including after adjacent pages have been modified.

These requirements are observable outside the VM metadata. A state-query table
alone cannot enforce them. The checked-copy `LabGuestMemory` implementation is
not a native VM backend.

## Minimal incompatible case

Take two adjacent 4 KiB pages A and B in one 16 KiB native protection unit. Commit
A RW; leave B reserved/inaccessible. A native pointer store into A must succeed;
a native pointer load or store into B must fault. One ordinary 16 KiB hardware
mapping cannot express both permissions:

- RW permits unauthorized access to B.
- READ incorrectly forbids stores to A and permits reads from B.
- NONE forbids permitted access to A as well as forbidden access to B.

For write tracking, unprotecting a whole unit after the first write to A also
makes writes to B/C/D unobservable. Marking all four dirty reports pages never
written. A per-4-KiB bitmap fixes neither enforcement nor observation.

Temporarily unprotecting a unit, executing an instruction, and reprotecting it
is not safe with arbitrary concurrent native threads: another thread can access
the unit in that interval. A global mutex taken only by the fault handler does
not block already-running pointer accesses. Suspended threads can own resources
needed by the handler. Therefore this is not a correct drop-in implementation.

## Architectural alternatives requiring agreement

1. **Keep the exact pinned API.** Keep affected units inaccessible and emulate
   permitted faulting memory instructions against private backing, with complete
   operand, atomicity, SIMD, cross-page and read/write-fault semantics. Requires a
   reviewed x86 instruction decoder/emulator and a supported PS4 context/signal
   ABI. This is a substantial new execution subsystem, not a small POSIX adapter.
   A restricted instruction subset must fail closed and cannot be presented as
   arbitrary-pointer compatibility. Performance is unknown.
2. **Make the PS4 runtime explicitly 16 KiB-aware.** Revise memory layout, loader,
   dispatch/plugin patching and VM consumers to use native-page operations and
   explicit dirty granularity. This changes the pinned runtime contract; it needs
   an authorized integration fork, new semantic tests and generated-layout input.
   It is not permission widening hidden inside `plat_mem_protect`.

The user delegated the performance-oriented choice, and alternative 2 is now
selected for isolated development. `native_vm16.{h,c}` implements an explicit
16 KiB candidate with bounded-task quiescent epochs; see `NATIVE-VM16.md` for
semantics and measured hosted costs. This is not yet a revised runtime-consumer
fork and does not satisfy the pinned 4 KiB API. The installed SDK, sibling
projects and `refs/` remain unchanged. A hosted Linux 4 KiB implementation would
not resolve this native PS4 constraint.

## Shared verification gates after the architecture is selected

- Reserve collision must preserve existing foreign mapping bytes/permissions;
  no unchecked `MAP_FIXED` replacement or query-then-map race.
- Commit/protect/decommit must validate full ranges, overflow and ownership
  before modifying state; define failure atomicity explicitly.
- Verify zero-on-recommit for subranges without erasing live neighbors.
- Track ordinary, atomic and cross-page stores; test concurrent writers and
  report/reset races, sorted output, capacity zero and truncated reports.
- Preserve pre-existing signal dispositions and alternate stacks; validate
  interaction with fibers, interruption, crash hooks and target teardown.
- Use hosted native-page models for semantic tests, SDK import/link gates, then
  original asset-free PS4 probes with bounded lifetimes. Hardware behavior cannot
  be inferred from a successful EBOOT build.
