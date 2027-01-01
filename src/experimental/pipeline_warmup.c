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
    warmup->queued = 0;
    warmup->next_slot = 0;
    warmup->cached = 0;
}

static void remove_request(LabPipelineWarmup *warmup, unsigned slot) {
    for (unsigned i = slot + 1; i < warmup->queued; ++i)
        warmup->queue[i - 1] = warmup->queue[i];
    --warmup->queued;
}

bool lab_pipeline_warmup_request(LabPipelineWarmup *warmup, const LabPipelineKey *key,
    LabPipelinePriority priority) {
    if (key->build != warmup->build ||
        (unsigned)priority > LAB_PIPELINE_REQUIRED) {
        ++warmup->rejected;
        return false;
    }
    unsigned lowest = 0;
    for (unsigned i = 0; i < warmup->queued; ++i) {
        LabPipelineRequest *request = &warmup->queue[i];
        if (key_equal(&request->key, key)) {
            if (priority > request->priority) {
                // A promotion joins the end of its new priority class.
                LabPipelineRequest promoted = {*key, priority};
                remove_request(warmup, i);
                warmup->queue[warmup->queued++] = promoted;
                ++warmup->promoted;
            }
            ++warmup->coalesced;
            return true;
        }
        if (request->priority <= warmup->queue[lowest].priority)
            lowest = i;
    }
    if (warmup->queued == LAB_PIPELINE_WARMUP_QUEUE) {
        if (priority <= warmup->queue[lowest].priority) {
            ++warmup->rejected;
            return false;
        }
        remove_request(warmup, lowest);
        ++warmup->displaced;
    }
    warmup->queue[warmup->queued++] = (LabPipelineRequest){*key, priority};
    ++warmup->enqueued;
    return true;
}

bool lab_pipeline_warmup_enqueue(LabPipelineWarmup *warmup, const LabPipelineKey *key) {
    return lab_pipeline_warmup_request(warmup, key, LAB_PIPELINE_REQUIRED);
}

bool lab_pipeline_warmup_next(LabPipelineWarmup *warmup, LabPipelineKey *key) {
    if (!warmup->queued) return false;
    unsigned highest = 0;
    for (unsigned i = 1; i < warmup->queued; ++i)
        if (warmup->queue[i].priority > warmup->queue[highest].priority)
            highest = i;
    *key = warmup->queue[highest].key;
    remove_request(warmup, highest);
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
