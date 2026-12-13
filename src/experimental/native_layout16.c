#include "native_layout16.h"
#include "native_vm16.h"
int lab_native_layout16(size_t reservation_bytes, const LabNativeSegment16 *segments,
                        size_t count, int *permissions, size_t capacity) {
    if (!reservation_bytes || reservation_bytes % LAB_VM16_PAGE
        || !permissions || capacity != reservation_bytes / LAB_VM16_PAGE
        || (count && !segments)) return 0;
    // Byte overlap validation is independent of native permission compatibility.
    // Layouts have few segments: bounded caller input, no allocation or sorting.
    for (size_t i = 0; i < count; ++i) {
        const LabNativeSegment16 *a = &segments[i];
        if (!a->bytes || a->offset >= reservation_bytes
            || a->bytes > reservation_bytes - a->offset
            || a->permission < LAB_VM16_NONE || a->permission > LAB_VM16_RW) return 0;
        for (size_t j = 0; j < i; ++j) {
            const LabNativeSegment16 *b = &segments[j];
            if (a->offset < b->offset + b->bytes && b->offset < a->offset + a->bytes) return 0;
        }
    }
    for (size_t i = 0; i < capacity; ++i) permissions[i] = LAB_VM16_RESERVED;
    for (size_t i = 0; i < count; ++i) {
        const LabNativeSegment16 *segment = &segments[i];
        // Strict policy: bytes outside segments cannot silently become
        // accessible. Require each covered native page to be fully populated
        // by compatible segments, checked in the second pass below.
        size_t end = (segment->offset + segment->bytes - 1) / LAB_VM16_PAGE + 1;
        for (size_t page = segment->offset / LAB_VM16_PAGE; page < end; ++page) {
            if (permissions[page] != LAB_VM16_RESERVED && permissions[page] != segment->permission) return 0;
            permissions[page] = segment->permission;
        }
    }
    for (size_t page = 0; page < capacity; ++page) {
        if (permissions[page] == LAB_VM16_RESERVED) continue;
        size_t low = page * LAB_VM16_PAGE, high = low + LAB_VM16_PAGE, covered = 0;
        for (size_t i = 0; i < count; ++i) {
            size_t first = segments[i].offset, end = first + segments[i].bytes;
            if (first < high && end > low) {
                if (first < low) first = low;
                if (end > high) end = high;
                covered += end - first;
            }
        }
        if (covered != LAB_VM16_PAGE) return 0;
    }
    return 1;
}
