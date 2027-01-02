#include "resource_cache.h"

#include <string.h>

uint64_t lab_resource_checksum(const uint8_t *data, size_t size) {
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

void lab_resource_cache_init(LabResourceCache *cache, uint64_t build,
    LabResourcePolicy policy, uint32_t capacity) {
    memset(cache, 0, sizeof(*cache));
    cache->build = build;
    cache->policy = policy;
    cache->capacity = capacity > LAB_RESOURCE_MAX_CAPACITY
        ? LAB_RESOURCE_MAX_CAPACITY : capacity;
}

uint32_t lab_resource_cache_retained(const LabResourceCache *cache) {
    uint32_t retained = 0;
    for (unsigned i = 0; i < LAB_RESOURCE_CACHE_SLOTS; ++i)
        if (cache->slots[i].used) retained += cache->slots[i].size;
    return retained;
}

static int oldest_slot(const LabResourceCache *cache) {
    int oldest = -1;
    for (unsigned i = 0; i < LAB_RESOURCE_CACHE_SLOTS; ++i) {
        if (!cache->slots[i].used) continue;
        if (oldest < 0 || cache->slots[i].order < cache->slots[oldest].order)
            oldest = (int)i;
    }
    return oldest;
}

static void evict_slot(LabResourceCache *cache, unsigned index) {
    if (cache->slots[index].prefetched)
        cache->wasted_prefetch_bytes += cache->slots[index].size;
    cache->reclaimed_bytes += cache->slots[index].size;
    ++cache->evictions;
    cache->slots[index].used = false;
}

static bool make_room(LabResourceCache *cache, uint32_t bytes) {
    while (lab_resource_cache_retained(cache) + bytes > cache->capacity) {
        int oldest = oldest_slot(cache);
        if (oldest < 0) return false;
        evict_slot(cache, (unsigned)oldest);
    }
    return true;
}

static int find_cached(const LabResourceCache *cache, uint32_t id) {
    for (unsigned i = 0; i < LAB_RESOURCE_CACHE_SLOTS; ++i)
        if (cache->slots[i].used && cache->slots[i].id == id) return (int)i;
    return -1;
}

static const LabResourceEntry *find_entry(const LabResourceManifest *manifest,
    uint32_t id, unsigned *index) {
    for (uint32_t i = 0; i < manifest->count; ++i) {
        if (manifest->entries[i].id == id) {
            if (index) *index = i;
            return &manifest->entries[i];
        }
    }
    return NULL;
}

static LabResourceResult validate_entry(const LabResourceEntry *entry,
    const uint8_t *backing, size_t backing_size, size_t out_capacity,
    const uint8_t **source) {
    if (!entry->size || entry->size > LAB_RESOURCE_MAX_ENTRY
        || entry->size > out_capacity)
        return LAB_RESOURCE_INVALID;
    if (entry->offset > backing_size || entry->size > backing_size - entry->offset)
        return LAB_RESOURCE_RANGE;
    *source = backing + entry->offset;
    if (lab_resource_checksum(*source, entry->size) != entry->checksum)
        return LAB_RESOURCE_MISMATCH;
    return LAB_RESOURCE_OK;
}

static int free_slot(const LabResourceCache *cache) {
    for (unsigned i = 0; i < LAB_RESOURCE_CACHE_SLOTS; ++i)
        if (!cache->slots[i].used) return (int)i;
    return -1;
}

static void store_entry(LabResourceCache *cache, const LabResourceEntry *entry,
    const uint8_t *source) {
    int existing = find_cached(cache, entry->id);
    if (existing >= 0) evict_slot(cache, (unsigned)existing);
    if (entry->size > cache->capacity || !make_room(cache, entry->size)) return;
    int slot_index = free_slot(cache);
    if (slot_index < 0) {
        slot_index = oldest_slot(cache);
        evict_slot(cache, (unsigned)slot_index);
    }
    LabResourceCacheSlot *slot = &cache->slots[slot_index];
    slot->used = true;
    slot->prefetched = false;
    slot->id = entry->id;
    slot->size = entry->size;
    slot->checksum = entry->checksum;
    slot->order = ++cache->next_order;
    memcpy(slot->data, source, entry->size);
}

void lab_resource_sequence_end(LabResourceCache *cache) {
    cache->have_previous = false;
}

// One predicted successor per bucket. A collision replaces the history,
// never a demand entry. Two matching observations admit one speculative read.
static const LabResourceEntry *observe(LabResourceCache *cache, const LabResourceManifest *manifest,
                                       uint32_t id) {
    if (cache->have_previous && cache->previous != id) {
        LabResourceTransition *old = &cache->transitions[cache->previous % LAB_RESOURCE_TRANSITIONS];
        if (old->seen && old->from == cache->previous && old->to == id)
            old->seen = 2;
        else
            *old = (LabResourceTransition){cache->previous, id, 1};
    }
    cache->previous = id;
    cache->have_previous = true;
    const LabResourceTransition *next = &cache->transitions[id % LAB_RESOURCE_TRANSITIONS];
    if (next->seen != 2 || next->from != id) return NULL;
    return find_entry(manifest, next->to, NULL);
}

static void prefetch(LabResourceCache *cache, const LabResourceEntry *entry,
    const uint8_t *backing, size_t backing_size) {
    if (!entry) return;
    // Read-ahead uses unused slots and bytes only. The caller's output
    // capacity applies to the requested entry, independently of its neighbor.
    if (find_cached(cache, entry->id) >= 0 || free_slot(cache) < 0
        || entry->size > cache->capacity - lab_resource_cache_retained(cache)) return;
    const uint8_t *source = NULL;
    if (validate_entry(entry, backing, backing_size, LAB_RESOURCE_MAX_ENTRY, &source)
        != LAB_RESOURCE_OK) return;
    store_entry(cache, entry, source);
    int slot = find_cached(cache, entry->id);
    if (slot < 0) return;
    cache->slots[slot].prefetched = true;
    ++cache->backing_reads;
    cache->backing_bytes += entry->size;
    cache->prefetched_bytes += entry->size;
}

uint64_t lab_resource_cache_reclaim(LabResourceCache *cache, uint32_t capacity) {
    if (capacity > LAB_RESOURCE_MAX_CAPACITY) capacity = LAB_RESOURCE_MAX_CAPACITY;
    cache->capacity = capacity;
    uint64_t before = cache->reclaimed_bytes;
    while (lab_resource_cache_retained(cache) > cache->capacity) {
        int oldest = oldest_slot(cache);
        if (oldest < 0) break;
        evict_slot(cache, (unsigned)oldest);
    }
    return cache->reclaimed_bytes - before;
}

LabResourceResult lab_resource_read(LabResourceCache *cache, uint64_t active_build,
    const LabResourceManifest *manifest, const uint8_t *backing, size_t backing_size,
    uint32_t id, uint8_t *out, size_t out_capacity) {
    if (!cache || !manifest || !manifest->entries || !backing || !out)
        return LAB_RESOURCE_INVALID;
    if (cache->build != active_build || manifest->build != active_build)
        return LAB_RESOURCE_STALE;
    unsigned index = 0;
    const LabResourceEntry *entry = find_entry(manifest, id, &index);
    if (!entry) return LAB_RESOURCE_NOT_FOUND;
    const uint8_t *source = NULL;
    LabResourceResult result = validate_entry(entry, backing, backing_size,
        out_capacity, &source);
    if (result != LAB_RESOURCE_OK) return result;
    const LabResourceEntry *next = cache->policy == LAB_RESOURCE_LEARN_ORDER
        ? observe(cache, manifest, id) : NULL;
    int cached = find_cached(cache, id);
    if (cached >= 0 && cache->slots[cached].size == entry->size
        && cache->slots[cached].checksum == entry->checksum) {
        memcpy(out, cache->slots[cached].data, entry->size);
        if (cache->slots[cached].prefetched) {
            cache->useful_prefetch_bytes += entry->size;
            cache->slots[cached].prefetched = false;
        }
        ++cache->hits;
        prefetch(cache, next, backing, backing_size);
        return LAB_RESOURCE_OK;
    }
    ++cache->backing_reads;
    cache->backing_bytes += entry->size;
    ++cache->misses;
    memcpy(out, source, entry->size);
    store_entry(cache, entry, source);
    if (cache->policy == LAB_RESOURCE_READ_AHEAD && index + 1 < manifest->count)
        next = &manifest->entries[index + 1];
    prefetch(cache, next, backing, backing_size);
    return LAB_RESOURCE_OK;
}
