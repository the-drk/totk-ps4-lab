#include "pipeline_warmup.h"

#include <string.h>

static bool key_equal(const LabPipelineKey *a, const LabPipelineKey *b) {
    return a->build == b->build && a->driver == b->driver
        && a->shader == b->shader && a->state == b->state;
}

uint64_t lab_pipeline_hash_bytes(const void *data, size_t size) {
    const unsigned char *bytes = data;
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

LabPipelineKey lab_pipeline_key(uint64_t build, uint64_t driver,
    uint64_t shader, uint64_t state) {
    return (LabPipelineKey){build, driver, shader, state};
}

void lab_pipeline_warmup_init(LabPipelineWarmup *warmup, uint64_t build) {
    memset(warmup, 0, sizeof(*warmup));
    warmup->build = build;
}

void lab_pipeline_warmup_rebind(LabPipelineWarmup *warmup, uint64_t build) {
    warmup->build = build;
    warmup->head = 0;
    warmup->queued = 0;
    warmup->next_slot = 0;
    warmup->cached = 0;
}

bool lab_pipeline_warmup_enqueue(LabPipelineWarmup *warmup, const LabPipelineKey *key) {
    if (key->build != warmup->build) {
        ++warmup->rejected;
        return false;
    }
    for (unsigned i = 0; i < warmup->queued; ++i) {
        unsigned slot = (warmup->head + i) % LAB_PIPELINE_WARMUP_QUEUE;
        if (key_equal(&warmup->queue[slot], key)) {
            ++warmup->coalesced;
            return true;
        }
    }
    if (warmup->queued == LAB_PIPELINE_WARMUP_QUEUE) {
        ++warmup->rejected;
        return false;
    }
    unsigned tail = (warmup->head + warmup->queued) % LAB_PIPELINE_WARMUP_QUEUE;
    warmup->queue[tail] = *key;
    ++warmup->queued;
    ++warmup->enqueued;
    return true;
}

bool lab_pipeline_warmup_next(LabPipelineWarmup *warmup, LabPipelineKey *key) {
    if (!warmup->queued) return false;
    *key = warmup->queue[warmup->head];
    warmup->head = (warmup->head + 1) % LAB_PIPELINE_WARMUP_QUEUE;
    --warmup->queued;
    ++warmup->consumed;
    return true;
}

bool lab_pipeline_warmup_lookup(LabPipelineWarmup *warmup,
    const LabPipelineKey *key, uint32_t *recipe) {
    if (key->build != warmup->build) return false;
    for (unsigned i = 0; i < warmup->cached; ++i) {
        if (key_equal(&warmup->cache[i].key, key)) {
            if (recipe) *recipe = warmup->cache[i].recipe;
            ++warmup->hits;
            return true;
        }
    }
    return false;
}

bool lab_pipeline_warmup_publish(LabPipelineWarmup *warmup,
    const LabPipelineKey *key, uint32_t recipe) {
    if (key->build != warmup->build) {
        ++warmup->rejected;
        return false;
    }
    for (unsigned i = 0; i < warmup->cached; ++i) {
        if (key_equal(&warmup->cache[i].key, key)) {
            warmup->cache[i].recipe = recipe;
            return true;
        }
    }
    if (warmup->cached == LAB_PIPELINE_CACHE_SLOTS) ++warmup->evicted;
    unsigned slot = warmup->next_slot;
    warmup->cache[slot] = (LabPipelineCacheEntry){*key, recipe};
    warmup->next_slot = (slot + 1) % LAB_PIPELINE_CACHE_SLOTS;
    if (warmup->cached < LAB_PIPELINE_CACHE_SLOTS) ++warmup->cached;
    ++warmup->misses;
    return true;
}
