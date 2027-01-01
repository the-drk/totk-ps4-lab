#include "pipeline_state_cache.h"

#include <string.h>

static bool state_valid(const LabPipeState *state) {
    return state && state->len >= LAB_PIPE_STATE_MIN_BYTES
        && state->len <= LAB_PIPE_STATE_MAX_BYTES;
}

static bool state_equal(const LabPipeState *a, const LabPipeState *b) {
    return a->len == b->len && memcmp(a->bytes, b->bytes, a->len) == 0;
}

static unsigned set_for_key(uint32_t key) {
    return key % LAB_PIPE_CACHE_SETS;
}

static int find_entry(const LabPipeCache *cache, unsigned set,
    const LabPipeState *state) {
    for (unsigned way = 0; way < LAB_PIPE_CACHE_WAYS; ++way) {
        const LabPipeEntry *entry = &cache->entries[set][way];
        if (entry->valid && state_equal(&entry->state, state))
            return (int)way;
    }
    return -1;
}

void lab_pipe_cache_init(LabPipeCache *cache) {
    if (!cache) return;
    memset(cache, 0, sizeof(*cache));
}

LabPipeResult lab_pipe_state_init(LabPipeState *state, uint16_t len,
    uint32_t seed) {
    if (!state || len < LAB_PIPE_STATE_MIN_BYTES
        || len > LAB_PIPE_STATE_MAX_BYTES)
        return LAB_PIPE_INVALID;
    memset(state, 0, sizeof(*state));
    state->len = len;
    uint32_t value = seed ^ 0x9e3779b9u;
    for (unsigned i = 0; i < len; ++i) {
        value = value * 1664525u + 1013904223u;
        state->bytes[i] = (uint8_t)(value >> 24);
    }
    return LAB_PIPE_OK;
}

uint32_t lab_pipe_state_hash(const LabPipeState *state) {
    if (!state || state->len == 0) return 0;
    uint32_t hash = 2166136261u;
    hash = (hash ^ (uint32_t)state->len) * 16777619u;
    for (unsigned i = 0; i < state->len; ++i)
        hash = (hash ^ state->bytes[i]) * 16777619u;
    return hash;
}

LabPipeResult lab_pipe_cache_probe(const LabPipeCache *cache, uint32_t key,
    const LabPipeState *state, uint32_t *identity, bool *found) {
    if (!cache || !state_valid(state) || !identity || !found)
        return LAB_PIPE_INVALID;
    *found = false;
    *identity = 0;
    unsigned set = set_for_key(key);
    int way = find_entry(cache, set, state);
    if (way < 0) return LAB_PIPE_OK;
    *found = true;
    *identity = cache->entries[set][way].identity;
    return LAB_PIPE_OK;
}

LabPipeResult lab_pipe_cache_put(LabPipeCache *cache, uint32_t key,
    const LabPipeState *state, uint32_t identity, bool *hit) {
    if (!cache || !state_valid(state) || !hit) {
        if (cache) cache->rejected++;
        return LAB_PIPE_INVALID;
    }
    *hit = false;
    unsigned set = set_for_key(key);
    int found = find_entry(cache, set, state);
    if (found >= 0) {
        LabPipeEntry *entry = &cache->entries[set][(unsigned)found];
        if (entry->identity != identity) {
            cache->rejected++;
            return LAB_PIPE_CONFLICT;
        }
        cache->hits++;
        *hit = true;
        return LAB_PIPE_OK;
    }

    unsigned way = cache->cursor[set];
    if (way >= LAB_PIPE_CACHE_WAYS) way = 0;
    cache->cursor[set] = (way + 1) % LAB_PIPE_CACHE_WAYS;
    LabPipeEntry *entry = &cache->entries[set][way];
    if (entry->valid) cache->evictions++;
    for (unsigned other = 0; other < LAB_PIPE_CACHE_WAYS; ++other) {
        if (other == way) continue;
        const LabPipeEntry *peer = &cache->entries[set][other];
        if (peer->valid && peer->key == key) {
            cache->collisions++;
            break;
        }
    }
    entry->valid = true;
    entry->key = key;
    entry->identity = identity;
    entry->state = *state;
    cache->misses++;
    cache->inserts++;
    return LAB_PIPE_OK;
}
