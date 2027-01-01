#include "native_texture16.h"

int lab_linear_textures_invalidate(void *context, const uintptr_t *pages, size_t count) {
    const LabLinearTextures *bindings = context;
    if (!bindings || !bindings->cache || (!pages && count) || !bindings->format ||
        bindings->format > LAB_TEXTURE_FORMAT_MAX) return 0;
    for (size_t i = 0; i < count; ++i)
        if (pages[i] % 4096 || (i && pages[i] <= pages[i - 1])) return 0;

    // Work on a fixed-size copy so a stale format on a later alias cannot
    // partially publish changes to earlier aliases.
    LabTextureCache next = *bindings->cache;
    for (unsigned slot = 0; slot < LAB_TEXTURE_CACHE_SLOTS; ++slot) {
        const LabTextureEntry *entry = &next.entries[slot];
        if (!entry->used) continue;
        if (entry->format != bindings->format) return 0;
        const uintptr_t row = entry->width * 4u;
        const uintptr_t pitch = bindings->pitch ? bindings->pitch : row;
        if (pitch < row || entry->height - 1u > (UINTPTR_MAX - (row - 1)) / pitch)
            return 0;
        const uintptr_t last = (entry->height - 1u) * pitch + row - 1;
        if (entry->address > UINTPTR_MAX - last) return 0;
        for (size_t i = 0; i < count; ++i) {
            const uintptr_t end = pages[i] + 4095;
            if (end < entry->address) continue;
            if (pages[i] > entry->address + last) break;
            uintptr_t lo = pages[i] > entry->address ? pages[i] - entry->address : 0;
            uintptr_t hi = end - entry->address;
            if (hi > last) hi = last;
            // Skip row padding. Bound dirty rows conservatively across a
            // page crossing, even when only a partial pixel was written.
            uint32_t first = (uint32_t)(lo / pitch) + (lo % pitch >= row);
            uint32_t final = (uint32_t)(hi / pitch);
            if (first > final) continue;
            LabTextureRect rect = {0, first, entry->width, final - first + 1};
            if (lab_texture_cache_store(&next, entry->address, &rect) != LAB_TEXTURE_OK)
                return 0;
        }
    }
    *bindings->cache = next;
    return 1;
}
