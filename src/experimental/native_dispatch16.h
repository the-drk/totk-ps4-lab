// Original native-owned dispatch offset table; not a plat_mem_* compatibility layer.
#ifndef LAB_NATIVE_DISPATCH16_H
#define LAB_NATIVE_DISPATCH16_H
#include <stddef.h>
#include <stdint.h>
typedef struct LabDispatch16 LabDispatch16;
typedef struct { size_t slot; uint32_t expected, replacement; } LabDispatch16Patch;
// Nonzero slots are validated host-function offsets by the caller. This API does
// not validate executable ownership, guest addresses, anchor arithmetic or lifetime.
LabDispatch16 *lab_dispatch16_new(const uint32_t *slots, size_t count);
// Acquire once per bounded task. Retain through all calls made from these slots;
// do not hold a lease while requesting a patch. No raw pointer survives leave.
const uint32_t *lab_dispatch16_enter(LabDispatch16 *table);
void lab_dispatch16_leave(LabDispatch16 *table);
// Serializes coordinators, excludes readers, compares every expected value,
// opens only owned native pages, applies the batch, reseals before publication.
// Returns 0 without slot changes on validation/allocation/open failures. Failure
// to reseal is fatal: admitting readers to writable dispatch data is forbidden.
// Empty batches succeed. Duplicates and zero expected/replacement are rejected.
int lab_dispatch16_patch(LabDispatch16 *table, const LabDispatch16Patch *patches, size_t count);
// External lifetime ownership: all tasks/coordinators must have stopped.
void lab_dispatch16_free(LabDispatch16 *table);
#endif
