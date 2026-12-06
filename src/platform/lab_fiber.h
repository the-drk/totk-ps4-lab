// Laboratory-only inspection of the fiber adapter; NOT part of the pinned platform.h.
// Used by tests and bring-up diagnostics to account for fiber stack reservations.
#ifndef TOTK_LAB_FIBER_H
#define TOTK_LAB_FIBER_H
#include <stddef.h>
#include "platform.h"
#ifdef __cplusplus
extern "C" {
#endif
// Describes the mapping behind a fiber created by plat_fiber_new. `guard_bytes` is the
// inaccessible low part of the `bytes`-long mapping at `base`; usable stack is the rest.
// Returns 0 for NULL or for a thread's own context (which has no adapter-owned stack).
int lab_fiber_stack_info(const PlatFiber *fiber, void **base, size_t *bytes, size_t *guard_bytes);
// Live fibers made by plat_fiber_new and the address space they reserve (guard included).
// Failed creations never change either value. Counters are atomic and approximate only
// in the sense that concurrent creators may interleave reads.
size_t lab_fiber_live_count(void);
size_t lab_fiber_reserved_bytes(void);
// Host granule used for rounding and the guard: max(native page size, 16 KiB), as lab_vm.
size_t lab_fiber_granule(void);
#ifdef __cplusplus
}
#endif
#endif
