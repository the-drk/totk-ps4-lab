# Virtual-memory adapter contract

`src/platform/mem_posix.c` defines the eleven `plat_mem_*` functions of the pinned runtime's `platform.h`:
reserve, alloc, commit, decommit, protect, state, written, fault_hook, fault_reads, readable, read.
`tests/mem_contract.c` checks them (host build with a 4 KiB hardware granule, a second with 16 KiB).

## Behaviour
- Reservations are `PROT_NONE` mappings at the exact address (`MAP_FIXED_NOREPLACE`), below 2^39, never
  overlapping another range of ours. Requests not 4 KiB aligned, zero-length or overflowing fail.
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

## Granule: decided, with a stated cost
The runtime works in **4 KiB** pages (single-page protect in cheats.c, dispatch.c, mods.c, plugin_init.c);
Orbis pages are **16 KiB**. Of the options (software-emulate 4 KiB over 16 KiB, patch the fork, or a separate
layout) the adapter takes the first, because it leaves the pinned runtime unmodified.

- **Logical granule 4 KiB** (all API behaviour and `plat_mem_state`), **hardware granule**
  `TOTK_LAB_MEM_GRANULE` (4096 on a host, 16384 for a console build).
- A hardware page's real protection is the most permissive of its four logical pages. So a 4 KiB page sealed
  read-only next to a writable one reports read-only logically but is **not write-protected** in hardware.
  Code that expects a fault from such a write (or from a read of a logical-NONE page sharing a live page) will
  not get one. The runtime's patch-and-reseal flows work; fault-driven detection does not.
- A logical page decommitted beside live ones is zeroed by hand, so recommitting it reads zero.
- Reservations need only 4 KiB alignment; hardware pages shared by neighbouring reservations are mapped once.
  Unreserved logical pages of a shared hardware page are physically mapped but report FREE.

Still to verify on the console: that nothing in the runtime depends on a hardware fault from a sub-16 KiB
protection (write watch is separately untracked), and the Orbis `mmap`/`madvise` behaviour.

## Evidence
Host only: 33 ctest tests pass, ASan/UBSan clean at both granules, TSan at 16 KiB, adapter objects at
x86-64-v2 with no IFUNC; 72 of 165 external functions defined. Nothing was run on the console; Orbis
`mmap` flag support (MAP_FIXED_NOREPLACE, MAP_NORESERVE, `madvise`) is unverified (risk R4).
