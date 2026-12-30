// Explicit native-page integration API, NOT the pinned 4 KiB plat_mem API.
#ifndef LAB_NATIVE_VM16_H
#define LAB_NATIVE_VM16_H
#include <stddef.h>
#include <stdint.h>
enum { LAB_VM16_PAGE = 16384 };
enum { LAB_VM16_RESERVED = -1, LAB_VM16_NONE, LAB_VM16_READ, LAB_VM16_RW };
typedef struct LabNativeVm16 LabNativeVm16;
// exact == 0 chooses an aligned address anywhere; nonzero is never replaced.
// Mapping/report sizes and offsets are whole 16 KiB pages. Only the
// access checks and prepare_write accept byte ranges. No implicit rounding.
LabNativeVm16 *lab_vm16_reserve(uintptr_t exact, size_t bytes, int watch);
void *lab_vm16_base(const LabNativeVm16 *vm);
size_t lab_vm16_size(const LabNativeVm16 *vm);
int lab_vm16_commit(LabNativeVm16 *vm, size_t offset, size_t bytes);
int lab_vm16_decommit(LabNativeVm16 *vm, size_t offset, size_t bytes);
int lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int permission);
int lab_vm16_state(const LabNativeVm16 *vm, size_t offset, size_t *end);
// Called by a separately owned fault router; no allocation, locks or logging.
// A handled write fault is retried. Never handles reads or logical READ/NONE.
int lab_vm16_write_fault(LabNativeVm16 *vm, uintptr_t address, int is_write);
// Check a nonempty span without unprotecting or dirtying any page. Keep the
// same lease through preparation and use so the mapping cannot change.
int lab_vm16_can_read(const LabNativeVm16 *vm, size_t offset, size_t bytes);
int lab_vm16_can_write(const LabNativeVm16 *vm, size_t offset, size_t bytes);
// Before a kernel/IO write, which may return EFAULT rather than invoke the
// user-space fault router. Byte range must lie wholly in logical RW pages.
// Conservatively dirties every intersecting native page, even on short/failed
// IO. Hold a pointer-user lease through completion, not merely submission.
// May coexist with other pointer users; not with mapping/reset mutations.
int lab_vm16_prepare_write(LabNativeVm16 *vm, size_t offset, size_t bytes);
// Addresses are native 16 KiB units, sorted. Reset only reported entries.
// UINT64_MAX for invalid range/unwatched. max=0 never resets anything.
uint64_t lab_vm16_written(LabNativeVm16 *vm, size_t offset, size_t bytes,
                         uintptr_t *pages, size_t max, int reset);
int lab_vm16_free(LabNativeVm16 *vm);
// Lifetime contract: reserve/commit/decommit/protect/reset/free require all
// pointer users and handlers quiescent. Read-only written/state queries may
// coexist with stores, but not with other API mutations. Release/acquire the
// caller's rendezvous before/after mutations. No hidden global stop-the-world.
#endif
