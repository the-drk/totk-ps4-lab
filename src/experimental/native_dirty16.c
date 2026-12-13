#include "native_dirty16.h"
#include "native_vm16.h"
uint64_t lab_native_dirty16_expand(const uintptr_t *native, size_t count,
    uintptr_t query, size_t bytes, uintptr_t *logical, size_t capacity) {
    if ((count && !native) || (capacity && !logical) || !bytes || bytes > UINTPTR_MAX - query)
        return UINT64_MAX;
    for (size_t i = 0; i < count; ++i)
        if (native[i] % LAB_VM16_PAGE || native[i] > UINTPTR_MAX - LAB_VM16_PAGE
            || (i && native[i] <= native[i - 1])) return UINT64_MAX;
    uintptr_t end = query + bytes;
    uint64_t required = 0;
    for (size_t i = 0; i < count; ++i) {
        uintptr_t start = native[i], stop = start + LAB_VM16_PAGE;
        if (stop <= query) continue;
        if (start >= end) break;
        if (start < query) start = query;
        if (stop > end) stop = end;
        start &= ~(uintptr_t)4095;
        for (; start < stop; start += 4096) {
            if (required < capacity) logical[required] = start;
            ++required;
        }
    }
    return required;
}
