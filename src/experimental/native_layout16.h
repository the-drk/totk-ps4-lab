#ifndef LAB_NATIVE_LAYOUT16_H
#define LAB_NATIVE_LAYOUT16_H
#include <stddef.h>
typedef struct {
    size_t offset, bytes;
    int permission; // LAB_VM16_NONE/READ/RW; not executable memory.
} LabNativeSegment16;
// Validate a synthetic byte-granular segment layout without mapping/mutation.
// Output has exactly reservation_bytes / LAB_VM16_PAGE entries. Holes stay
// RESERVED. Segments sharing a native page must have identical permissions;
// overlapping segments are rejected even if permissions match. No sorting or
// rounding of caller addresses. A touched native page must be fully covered;
// even a one-byte unowned hole is rejected. On failure output is unspecified.
// This is a planning tool, not guest layout relocation or a loader replacement.
int lab_native_layout16(size_t reservation_bytes, const LabNativeSegment16 *segments,
                        size_t count, int *permissions, size_t capacity);
#endif
