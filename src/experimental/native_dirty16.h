#ifndef LAB_NATIVE_DIRTY16_H
#define LAB_NATIVE_DIRTY16_H
#include <stddef.h>
#include <stdint.h>
// Expand sorted unique native dirty page addresses into conservative 4 KiB
// logical cache invalidations intersecting [query, query + bytes). This does
// not assert that every logical unit was written. Source remains untouched.
// Returns required output count; writes min(required, capacity) entries.
// UINT64_MAX on malformed input/range. Validate before writing output.
// Output and input must not overlap. No mutation/reset or epoch ownership here.
uint64_t lab_native_dirty16_expand(const uintptr_t *native, size_t count,
    uintptr_t query, size_t bytes, uintptr_t *logical, size_t capacity);
#endif
