#include "texture_cache.h"

#include <stddef.h>

static bool rect_ok(const LabTextureEntry *entry, const LabTextureRect *r) {
    if (!r || !r->w || !r->h) return false;
    if (r->x >= entry->width || r->y >= entry->height) return false;
    if (r->w > entry->width - r->x || r->h > entry->height - r->y) return false;
    return true;
}

static bool touches(const LabTextureRect *a, const LabTextureRect *b) {
    return a->x <= b->x + b->w && b->x <= a->x + a->w
        && a->y <= b->y + b->h && b->y <= a->y + a->h;
}

static LabTextureRect bounding(const LabTextureRect *a, const LabTextureRect *b) {
    uint32_t x0 = a->x < b->x ? a->x : b->x;
    uint32_t y0 = a->y < b->y ? a->y : b->y;
    uint32_t x1 = a->x + a->w > b->x + b->w ? a->x + a->w : b->x + b->w;
    uint32_t y1 = a->y + a->h > b->y + b->h ? a->y + a->h : b->y + b->h;
    return (LabTextureRect){x0, y0, x1 - x0, y1 - y0};
}

static bool is_full(const LabTextureEntry *entry, const LabTextureRect *r) {
    return r->x == 0 && r->y == 0 && r->w == entry->width && r->h == entry->height;
}

static void add_dirty(LabTextureCache *cache, LabTextureEntry *entry,
    const LabTextureRect *rect) {
    if (entry->dirty_full) return;
    if (is_full(entry, rect)) {
        entry->dirty_full = true;
        entry->dirty_count = 0;
        return;
    }
    LabTextureRect merged = *rect;
    bool merged_any = false;
    uint32_t i = 0;
    while (i < entry->dirty_count) {
        if (touches(&merged, &entry->dirty[i])) {
            merged = bounding(&merged, &entry->dirty[i]);
            entry->dirty[i] = entry->dirty[entry->dirty_count - 1];
            entry->dirty_count--;
            merged_any = true;
            cache->dirty_merges++;
            i = 0;
            continue;
        }
        i++;
    }
    if (is_full(entry, &merged)) {
        entry->dirty_full = true;
        entry->dirty_count = 0;
        return;
    }
    if (entry->dirty_count == LAB_TEXTURE_MAX_RECTS) {
        LabTextureRect box = merged;
        for (uint32_t j = 0; j < entry->dirty_count; ++j)
            box = bounding(&box, &entry->dirty[j]);
        cache->dirty_merges++;
        if (is_full(entry, &box)) {
            entry->dirty_full = true;
            entry->dirty_count = 0;
            return;
        }
        entry->dirty[0] = box;
        entry->dirty_count = 1;
        return;
    }
    entry->dirty[entry->dirty_count++] = merged;
    (void)merged_any;
}

static LabTextureEntry *find_entry(LabTextureCache *cache, uintptr_t address) {
    for (uint32_t i = 0; i < LAB_TEXTURE_CACHE_SLOTS; ++i)
        if (cache->entries[i].used && cache->entries[i].address == address)
            return &cache->entries[i];
    return NULL;
}

static void reset_entry(LabTextureEntry *entry) {
    uint64_t saved = entry->invalidations;
    *entry = (LabTextureEntry){0};
    entry->invalidations = saved;
}

void lab_texture_cache_init(LabTextureCache *cache) {
    if (!cache) return;
    *cache = (LabTextureCache){0};
}

LabTextureResult lab_texture_cache_acquire(LabTextureCache *cache,
    uintptr_t address, uint32_t width, uint32_t height, uint32_t format,
    LabTextureEntry **out) {
    if (!out) return LAB_TEXTURE_INVALID;
    *out = NULL;
    if (!cache || !address || !width || !height
        || width > LAB_TEXTURE_MAX_DIM || height > LAB_TEXTURE_MAX_DIM
        || !format || format > LAB_TEXTURE_FORMAT_MAX)
        return LAB_TEXTURE_INVALID;

    LabTextureEntry *entry = find_entry(cache, address);
    if (entry) {
        if (entry->width == width && entry->height == height
            && entry->format == format) {
            entry->order = ++cache->next_order;
            *out = entry;
            return LAB_TEXTURE_OK;
        }
        if (entry->in_flight) return LAB_TEXTURE_BUSY;
        reset_entry(entry);
        entry->used = true;
        entry->address = address;
        entry->width = width;
        entry->height = height;
        entry->format = format;
        entry->dirty_full = true;
        entry->order = ++cache->next_order;
        cache->invalidations++;
        *out = entry;
        return LAB_TEXTURE_OK;
    }

    LabTextureEntry *slot = NULL;
    for (uint32_t i = 0; i < LAB_TEXTURE_CACHE_SLOTS; ++i) {
        if (!cache->entries[i].used) { slot = &cache->entries[i]; break; }
    }
    if (!slot) {
        for (uint32_t i = 0; i < LAB_TEXTURE_CACHE_SLOTS; ++i) {
            LabTextureEntry *candidate = &cache->entries[i];
            if (candidate->in_flight) continue;
            if (!slot || candidate->order < slot->order) slot = candidate;
        }
    }
    if (!slot) return LAB_TEXTURE_FULL;
    if (slot->used) {
        reset_entry(slot);
        cache->evictions++;
    }
    slot->used = true;
    slot->address = address;
    slot->width = width;
    slot->height = height;
    slot->format = format;
    slot->dirty_full = true;
    slot->order = ++cache->next_order;
    *out = slot;
    return LAB_TEXTURE_OK;
}

LabTextureResult lab_texture_cache_store(LabTextureCache *cache,
    uintptr_t address, const LabTextureRect *rect) {
    if (!cache || !rect) return LAB_TEXTURE_INVALID;
    LabTextureEntry *entry = find_entry(cache, address);
    if (!entry) return LAB_TEXTURE_NOT_FOUND;
    if (!rect_ok(entry, rect)) return LAB_TEXTURE_INVALID;
    add_dirty(cache, entry, rect);
    return LAB_TEXTURE_OK;
}

LabTextureResult lab_texture_cache_plan_upload(LabTextureCache *cache,
    uintptr_t address, LabTextureRect *rects, uint32_t capacity, uint32_t *count) {
    if (!cache || !count) return LAB_TEXTURE_INVALID;
    *count = 0;
    const LabTextureEntry *entry = find_entry(cache, address);
    if (!entry) return LAB_TEXTURE_NOT_FOUND;
    if (entry->in_flight) return LAB_TEXTURE_BUSY;
    const uint32_t needed = entry->dirty_full ? 1 : entry->dirty_count;
    if (needed > capacity || (needed && !rects)) return LAB_TEXTURE_INVALID;
    if (entry->dirty_full)
        rects[0] = (LabTextureRect){0, 0, entry->width, entry->height};
    else
        for (uint32_t i = 0; i < needed; ++i) rects[i] = entry->dirty[i];
    *count = needed;
    return LAB_TEXTURE_OK;
}

static void commit_upload(LabTextureCache *cache, LabTextureEntry *entry) {
    if (entry->dirty_full || entry->dirty_count) ++cache->uploads;
    entry->dirty_full = false;
    entry->dirty_count = 0;
    entry->resident = true;
}

LabTextureResult lab_texture_cache_upload(LabTextureCache *cache,
    uintptr_t address, LabTextureRect *rects, uint32_t capacity, uint32_t *count) {
    LabTextureResult result = lab_texture_cache_plan_upload(cache, address, rects, capacity, count);
    if (result == LAB_TEXTURE_OK) commit_upload(cache, find_entry(cache, address));
    return result;
}

LabTextureResult lab_texture_cache_submit_upload(LabTextureCache *cache, uintptr_t address) {
    if (!cache) return LAB_TEXTURE_INVALID;
    LabTextureEntry *entry = find_entry(cache, address);
    if (!entry) return LAB_TEXTURE_NOT_FOUND;
    if (entry->in_flight) return LAB_TEXTURE_BUSY;
    commit_upload(cache, entry);
    entry->in_flight = true;
    return LAB_TEXTURE_OK;
}

LabTextureResult lab_texture_cache_begin_use(LabTextureCache *cache,
    uintptr_t address) {
    if (!cache) return LAB_TEXTURE_INVALID;
    LabTextureEntry *entry = find_entry(cache, address);
    if (!entry) return LAB_TEXTURE_NOT_FOUND;
    if (entry->in_flight) return LAB_TEXTURE_BUSY;
    if (!entry->resident || entry->dirty_full || entry->dirty_count)
        return LAB_TEXTURE_PENDING;
    entry->in_flight = true;
    return LAB_TEXTURE_OK;
}

LabTextureResult lab_texture_cache_end_use(LabTextureCache *cache,
    uintptr_t address) {
    if (!cache) return LAB_TEXTURE_INVALID;
    LabTextureEntry *entry = find_entry(cache, address);
    if (!entry) return LAB_TEXTURE_NOT_FOUND;
    if (!entry->in_flight) return LAB_TEXTURE_PENDING;
    entry->in_flight = false;
    return LAB_TEXTURE_OK;
}

LabTextureResult lab_texture_cache_release(LabTextureCache *cache,
    uintptr_t address) {
    if (!cache) return LAB_TEXTURE_INVALID;
    LabTextureEntry *entry = find_entry(cache, address);
    if (!entry) return LAB_TEXTURE_NOT_FOUND;
    if (entry->in_flight) return LAB_TEXTURE_BUSY;
    entry->used = false;
    cache->invalidations++;
    return LAB_TEXTURE_OK;
}
