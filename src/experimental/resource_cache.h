#ifndef LAB_RESOURCE_CACHE_H
#define LAB_RESOURCE_CACHE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Synthetic resource index and bounded cache replay model. It is not the
// private 1.4.3 layout or a runtime loader.
enum {
    LAB_RESOURCE_MAX_ENTRY = 64,
    LAB_RESOURCE_CACHE_SLOTS = 8,
    LAB_RESOURCE_TRANSITIONS = 16,
    LAB_RESOURCE_MAX_CAPACITY = LAB_RESOURCE_MAX_ENTRY * LAB_RESOURCE_CACHE_SLOTS,
};

typedef struct {
    uint32_t id;
    uint64_t offset;
    uint32_t size;
    uint64_t checksum;
} LabResourceEntry;

typedef struct {
    uint64_t build;
    const LabResourceEntry *entries;
    uint32_t count;
} LabResourceManifest;

typedef enum {
    LAB_RESOURCE_OK,
    LAB_RESOURCE_INVALID,
    LAB_RESOURCE_STALE,
    LAB_RESOURCE_NOT_FOUND,
    LAB_RESOURCE_RANGE,
    LAB_RESOURCE_MISMATCH,
} LabResourceResult;

typedef enum {
    LAB_RESOURCE_READ_ONE,
    LAB_RESOURCE_READ_AHEAD,
    LAB_RESOURCE_LEARN_ORDER,
} LabResourcePolicy;

typedef struct {
    bool used, prefetched;
    uint32_t id;
    uint32_t size;
    uint64_t checksum;
    uint64_t order;
    uint8_t data[LAB_RESOURCE_MAX_ENTRY];
} LabResourceCacheSlot;

typedef struct {
    uint32_t from, to;
    unsigned seen;
} LabResourceTransition;

typedef struct {
    uint64_t build;
    LabResourcePolicy policy;
    uint32_t capacity;
    LabResourceCacheSlot slots[LAB_RESOURCE_CACHE_SLOTS];
    uint64_t next_order;
    uint64_t backing_reads, backing_bytes;
    uint64_t hits, misses, prefetched_bytes;
    uint64_t evictions, reclaimed_bytes;
    uint64_t useful_prefetch_bytes, wasted_prefetch_bytes;
    LabResourceTransition transitions[LAB_RESOURCE_TRANSITIONS];
    uint32_t previous;
    bool have_previous;
} LabResourceCache;

// FNV-1a over bytes. Entries bind their expected checksum to the build manifest.
uint64_t lab_resource_checksum(const uint8_t *data, size_t size);

void lab_resource_cache_init(LabResourceCache *cache, uint64_t build,
    LabResourcePolicy policy, uint32_t capacity);

// Stop learning across unrelated sequences. Retain predictions for this build.
void lab_resource_sequence_end(LabResourceCache *cache);

// Total bytes currently held by cached entries.
uint32_t lab_resource_cache_retained(const LabResourceCache *cache);

// Reduce capacity and evict oldest entries until retained bytes fit.
// Returns the number of bytes reclaimed.
uint64_t lab_resource_cache_reclaim(LabResourceCache *cache, uint32_t capacity);

// Validate the manifest against the active build and read one resource from
// the synthetic backing file through the bounded cache. Cached entries are
// verified when stored; out is only written on success.
LabResourceResult lab_resource_read(LabResourceCache *cache, uint64_t active_build,
    const LabResourceManifest *manifest, const uint8_t *backing, size_t backing_size,
    uint32_t id, uint8_t *out, size_t out_capacity);

#endif
