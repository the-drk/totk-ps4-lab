#ifndef LAB_PIPELINE_WARMUP_H
#define LAB_PIPELINE_WARMUP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for pipeline cache keys and bounded warmup work. The caller
// owns the real pipeline objects and passes an opaque recipe identifier.
enum {
    LAB_PIPELINE_WARMUP_QUEUE = 4,
    LAB_PIPELINE_CACHE_SLOTS = 16,
};

typedef struct {
    uint64_t build;  // lab build identity
    uint64_t driver; // device and driver identity
    uint64_t shader; // prepared SPIR-V hash
    uint64_t state;  // fixed pipeline state recipe hash
} LabPipelineKey;

typedef struct {
    LabPipelineKey key;
    uint32_t recipe;
} LabPipelineCacheEntry;

typedef enum {
    LAB_PIPELINE_PREDICTED,
    LAB_PIPELINE_RESOURCE_HINT,
    LAB_PIPELINE_REQUIRED,
} LabPipelinePriority;

typedef struct {
    LabPipelineKey key;
    LabPipelinePriority priority;
} LabPipelineRequest;

typedef struct {
    uint64_t build;
    LabPipelineRequest queue[LAB_PIPELINE_WARMUP_QUEUE];
    unsigned queued;
    LabPipelineCacheEntry cache[LAB_PIPELINE_CACHE_SLOTS];
    unsigned next_slot, cached;
    uint64_t enqueued, coalesced, rejected, consumed, displaced, promoted;
    uint64_t misses, hits, evicted;
} LabPipelineWarmup;

// FNV-1a over bytes. Used for stable shader, state and driver identity hashes.
uint64_t lab_pipeline_hash_bytes(const void *data, size_t size);

LabPipelineKey lab_pipeline_key(uint64_t build, uint64_t driver,
    uint64_t shader, uint64_t state);

void lab_pipeline_warmup_init(LabPipelineWarmup *warmup, uint64_t build);

// Drop all queued and cached entries and switch to a new build identity.
void lab_pipeline_warmup_rebind(LabPipelineWarmup *warmup, uint64_t build);

// Queue one warmup request. A duplicate queued key coalesces. A stale build
// key or a full queue is rejected without evicting existing work.
bool lab_pipeline_warmup_enqueue(LabPipelineWarmup *warmup, const LabPipelineKey *key);

// Coalescing can promote a queued key. When full, replace the newest request
// at the lowest priority only if the new priority is higher.
bool lab_pipeline_warmup_request(LabPipelineWarmup *warmup, const LabPipelineKey *key,
    LabPipelinePriority priority);

// Take the oldest key at the highest priority. Returns false when empty.
bool lab_pipeline_warmup_next(LabPipelineWarmup *warmup, LabPipelineKey *key);

// True only for an exact key match under the current build. Counts one hit.
bool lab_pipeline_warmup_lookup(LabPipelineWarmup *warmup,
    const LabPipelineKey *key, uint32_t *recipe);

// Publish a pipeline created for a miss. Older cache entries are evicted in
// insertion order when the bounded cache is full.
bool lab_pipeline_warmup_publish(LabPipelineWarmup *warmup,
    const LabPipelineKey *key, uint32_t recipe);

#endif
