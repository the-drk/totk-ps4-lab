#ifndef LAB_PIPELINE_STATE_CACHE_H
#define LAB_PIPELINE_STATE_CACHE_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for a set-associative pipeline-state replay cache with full
// state comparison and round-robin replacement, based on the PC runtime
// pipe_cache_check.py pattern (MIT). It uses synthetic state bytes and keys.
// It is not a Vulkan pipeline cache, a graphics pipeline object or a driver
// cache-hit check.
enum {
    LAB_PIPE_STATE_MIN_BYTES = 352,
    LAB_PIPE_STATE_MAX_BYTES = 365,
    LAB_PIPE_CACHE_SETS = 8,
    LAB_PIPE_CACHE_WAYS = 4,
    LAB_PIPE_CACHE_SLOTS = LAB_PIPE_CACHE_SETS * LAB_PIPE_CACHE_WAYS,
};

typedef enum {
    LAB_PIPE_OK,
    LAB_PIPE_INVALID,
    LAB_PIPE_CONFLICT,
} LabPipeResult;

typedef struct {
    uint8_t bytes[LAB_PIPE_STATE_MAX_BYTES];
    uint16_t len;
} LabPipeState;

typedef struct {
    bool valid;
    uint32_t key;
    uint32_t identity;
    LabPipeState state;
} LabPipeEntry;

typedef struct {
    LabPipeEntry entries[LAB_PIPE_CACHE_SETS][LAB_PIPE_CACHE_WAYS];
    unsigned cursor[LAB_PIPE_CACHE_SETS];
    unsigned hits;
    unsigned misses;
    unsigned inserts;
    unsigned collisions;
    unsigned evictions;
    unsigned rejected;
} LabPipeCache;

void lab_pipe_cache_init(LabPipeCache *cache);

// Build a deterministic synthetic state of a supported size.
LabPipeResult lab_pipe_state_init(LabPipeState *state, uint16_t len,
    uint32_t seed);

// Hash state length and bytes with a 32-bit FNV-1a variant.
uint32_t lab_pipe_state_hash(const LabPipeState *state);

// Read-only lookup of the target set. A match requires equal length and equal
// bytes in full. It returns the stored identity and does not change counters
// or replacement order.
LabPipeResult lab_pipe_cache_probe(const LabPipeCache *cache, uint32_t key,
    const LabPipeState *state, uint32_t *identity, bool *found);

// Look up a state in the set selected by the key. A full-state match with the
// same identity counts a hit and keeps replacement order. A full-state match
// with a different identity is rejected as a conflict. A miss replaces the
// next way in round-robin order, counts evictions and counts one tag collision
// when another entry in the set holds the same key with different state.
LabPipeResult lab_pipe_cache_put(LabPipeCache *cache, uint32_t key,
    const LabPipeState *state, uint32_t identity, bool *hit);

#endif
