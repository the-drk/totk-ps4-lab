# Virtual-memory adapter contract

`src/platform/mem_posix.c` defines the eleven `plat_mem_*` functions of the pinned runtime's `platform.h`:
reserve, alloc, commit, decommit, protect, state, written, fault_hook, fault_reads, readable, read.
`tests/mem_contract.c` checks them (host build at 4 KiB, a second build at 16 KiB).

## Behaviour
- Reservations are `PROT_NONE` mappings at the exact address (`MAP_FIXED_NOREPLACE`), below 2^39, never
  overlapping another range of ours. Misaligned, zero-length or overflowing requests fail.
- A per-range page-state table answers `plat_mem_state` without touching pages.
- Commit makes only reserved pages read-write; committed pages keep contents and protection.
  Decommit drops contents (`MADV_DONTNEED`) and returns pages to reserved.
- `protect` fails unless every page is committed. `plat_mem_alloc` ranges are tracked too, because the
  runtime seals its dispatch table with `plat_mem_protect` on an alloc'd pointer.
- `readable` / `read` vouch only for memory managed here; anything else is "not readable" (conservative).

## Not done, and why
- **Write watch.** `plat_mem_written` returns `UINT64_MAX` ("not tracked"), which the header allows.
  Whether the runtime tolerates that is unverified; real tracking needs a fault handler or kernel support.
- **Fault hook.** Stored, never called. A SIGSEGV handler conflicts with the crash handlers (risk R5).
- No unmap/free of reservations (the header says memory is kept until exit).

## Blocking finding: granule
The runtime works in **4 KiB** pages (single-page protect in cheats.c, dispatch.c, mods.c, plugin_init.c).
Orbis pages are **16 KiB**. The adapter has a `TOTK_LAB_MEM_GRANULE` and fails unaligned requests rather than
rounding (rounding would silently change neighbouring pages' protection). Built at 16 KiB it passes the same
contract but the runtime's 4 KiB single-page operations would then fail. Options, not yet chosen:
1. emulate 4 KiB permissions in software over 16 KiB backing (as `lab_guest` does), which cannot cover code
   that executes or is accessed through raw host pointers;
2. patch the runtime fork so such pages are 16 KiB aligned;
3. keep the guest address space on its own 16 KiB-aligned layout.
This needs a decision before any console run of the real runtime.

## Evidence
Host only: 33 ctest tests pass, ASan/UBSan clean at both granules, TSan at 16 KiB, adapter objects at
x86-64-v2 with no IFUNC; 72 of 165 external functions defined. Nothing was run on the console; Orbis
`mmap` flag support (MAP_FIXED_NOREPLACE, MAP_NORESERVE, `madvise`) is unverified (risk R4).
