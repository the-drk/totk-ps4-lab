#include "pipeline_state_cache.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "pipeline state cache contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static int hash_changes_on_every_byte(uint16_t len, uint32_t seed) {
    LabPipeState base;
    LabPipeState changed;
    CHECK(lab_pipe_state_init(&base, len, seed) == LAB_PIPE_OK);
    uint32_t base_hash = lab_pipe_state_hash(&base);
    for (unsigned i = 0; i < len; ++i) {
        changed = base;
        changed.bytes[i] ^= 0x5au;
        CHECK(lab_pipe_state_hash(&changed) != base_hash);
    }
    return 0;
}

int main(void) {
    LabPipeCache cache;
    LabPipeState state;
    LabPipeState other;
    uint32_t identity = 0;
    bool hit = false;
    bool found = false;
    unsigned rejected = 0;
    const uint16_t sizes[2] = { 352, 365 };

    lab_pipe_cache_init(&cache);
    CHECK(cache.hits == 0 && cache.misses == 0 && cache.inserts == 0
        && cache.collisions == 0 && cache.evictions == 0
        && cache.rejected == 0);
    for (unsigned set = 0; set < LAB_PIPE_CACHE_SETS; ++set)
        CHECK(cache.cursor[set] == 0);

    CHECK(lab_pipe_state_init(NULL, 352, 1) == LAB_PIPE_INVALID);
    CHECK(lab_pipe_state_init(&state, LAB_PIPE_STATE_MIN_BYTES - 1, 1)
        == LAB_PIPE_INVALID);
    CHECK(lab_pipe_state_init(&state, LAB_PIPE_STATE_MAX_BYTES + 1, 1)
        == LAB_PIPE_INVALID);
    CHECK(lab_pipe_cache_probe(NULL, 0, &state, &identity, &found)
        == LAB_PIPE_INVALID);
    CHECK(lab_pipe_cache_put(NULL, 0, &state, 1, &hit) == LAB_PIPE_INVALID);
    CHECK(lab_pipe_cache_put(&cache, 0, &state, 1, &hit) == LAB_PIPE_INVALID);
    rejected++;
    CHECK(cache.rejected == rejected);

    for (unsigned i = 0; i < 2; ++i) {
        uint16_t len = sizes[i];
        LabPipeState a;
        LabPipeState b;
        CHECK(lab_pipe_state_init(&a, len, 11 + i) == LAB_PIPE_OK);
        CHECK(lab_pipe_state_init(&b, len, 11 + i) == LAB_PIPE_OK);
        CHECK(a.len == len && memcmp(a.bytes, b.bytes, len) == 0);
        CHECK(lab_pipe_state_hash(&a) == lab_pipe_state_hash(&b));
        CHECK(hash_changes_on_every_byte(len, 11 + i) == 0);
        LabPipeState c;
        CHECK(lab_pipe_state_init(&c, len, 99 + i) == LAB_PIPE_OK);
        CHECK(lab_pipe_state_hash(&a) != lab_pipe_state_hash(&c));
        LabPipeState prefix;
        CHECK(lab_pipe_state_init(&prefix, sizes[1 - i], 11 + i)
            == LAB_PIPE_OK);
        CHECK(prefix.len != a.len);
        CHECK(lab_pipe_state_hash(&prefix) != lab_pipe_state_hash(&a));
    }
    puts("PASS pipeline state cache hashes separate lengths and changed bytes");

    // Full comparison across every byte with a forced key collision.
    CHECK(lab_pipe_state_init(&state, 352, 7) == LAB_PIPE_OK);
    CHECK(lab_pipe_cache_put(&cache, 9 * 100 + 1, &state, 1000, &hit)
        == LAB_PIPE_OK && !hit);
    for (unsigned i = 0; i < 352; ++i) {
        other = state;
        other.bytes[i] ^= 1u;
        CHECK(lab_pipe_cache_put(&cache, 9 * 100 + 1, &other, i + 1,
            &hit) == LAB_PIPE_OK && !hit);
        CHECK(lab_pipe_cache_put(&cache, 9 * 100 + 1, &other, i + 1, &hit)
            == LAB_PIPE_OK && hit);
    }
    CHECK(cache.hits == 352 && cache.misses == 353 && cache.inserts == 353);
    CHECK(lab_pipe_cache_put(&cache, 9 * 100 + 1, &state, 1000, &hit)
        == LAB_PIPE_OK);
    CHECK(lab_pipe_cache_probe(&cache, 9 * 100 + 1, &state, &identity, &found)
        == LAB_PIPE_OK);
    CHECK(found && identity == 1000);
    CHECK(lab_pipe_cache_put(&cache, 9 * 100 + 1, &state, 1001, &hit)
        == LAB_PIPE_CONFLICT && !hit);
    rejected++;
    CHECK(cache.rejected == rejected);
    puts("PASS pipeline state cache compares the full state on forced tag collisions");

    // Length is part of a match even when the prefix bytes are identical.
    lab_pipe_cache_init(&cache);
    CHECK(lab_pipe_state_init(&state, 352, 5) == LAB_PIPE_OK);
    CHECK(lab_pipe_state_init(&other, 365, 5) == LAB_PIPE_OK);
    memcpy(other.bytes, state.bytes, state.len);
    CHECK(lab_pipe_cache_put(&cache, 16, &state, 1, &hit) == LAB_PIPE_OK
        && !hit);
    CHECK(lab_pipe_cache_put(&cache, 16, &other, 2, &hit) == LAB_PIPE_OK
        && !hit);
    CHECK(lab_pipe_cache_probe(&cache, 16, &state, &identity, &found)
        == LAB_PIPE_OK && found && identity == 1);
    CHECK(lab_pipe_cache_probe(&cache, 16, &other, &identity, &found)
        == LAB_PIPE_OK && found && identity == 2);
    puts("PASS pipeline state cache keeps lengths distinct");

    // Round-robin replacement order inside one set.
    lab_pipe_cache_init(&cache);
    const uint32_t forced_key = 3;
    LabPipeState samples[LAB_PIPE_CACHE_WAYS + 1];
    for (unsigned i = 0; i <= LAB_PIPE_CACHE_WAYS; ++i) {
        CHECK(lab_pipe_state_init(&samples[i], 352, 500 + i) == LAB_PIPE_OK);
    }
    for (unsigned i = 0; i < LAB_PIPE_CACHE_WAYS; ++i) {
        CHECK(lab_pipe_cache_put(&cache, forced_key, &samples[i], 50 + i,
            &hit) == LAB_PIPE_OK && !hit);
    }
    CHECK(cache.misses == LAB_PIPE_CACHE_WAYS
        && cache.inserts == LAB_PIPE_CACHE_WAYS && cache.evictions == 0
        && cache.collisions == LAB_PIPE_CACHE_WAYS - 1);
    for (unsigned i = 0; i < LAB_PIPE_CACHE_WAYS; ++i) {
        CHECK(lab_pipe_cache_probe(&cache, forced_key, &samples[i], &identity,
            &found) == LAB_PIPE_OK && found && identity == 50 + i);
    }
    // A hit does not move the replacement cursor.
    CHECK(lab_pipe_cache_put(&cache, forced_key, &samples[1], 51, &hit)
        == LAB_PIPE_OK && hit);
    CHECK(cache.hits == 1);
    CHECK(lab_pipe_cache_put(&cache, forced_key, &samples[LAB_PIPE_CACHE_WAYS],
        99, &hit) == LAB_PIPE_OK && !hit);
    CHECK(cache.evictions == 1 && cache.collisions == LAB_PIPE_CACHE_WAYS);
    CHECK(lab_pipe_cache_probe(&cache, forced_key, &samples[0], &identity,
        &found) == LAB_PIPE_OK && !found);
    for (unsigned i = 2; i < LAB_PIPE_CACHE_WAYS; ++i) {
        CHECK(lab_pipe_cache_probe(&cache, forced_key, &samples[i], &identity,
            &found) == LAB_PIPE_OK && found && identity == 50 + i);
    }
    CHECK(lab_pipe_cache_probe(&cache, forced_key,
        &samples[LAB_PIPE_CACHE_WAYS], &identity, &found) == LAB_PIPE_OK
        && found && identity == 99);
    // A different key in the same set replaces the next way, not a new set.
    LabPipeState extra;
    CHECK(lab_pipe_state_init(&extra, 352, 900) == LAB_PIPE_OK);
    CHECK(lab_pipe_cache_put(&cache, forced_key + LAB_PIPE_CACHE_SETS, &extra,
        100, &hit) == LAB_PIPE_OK && !hit);
    CHECK(cache.evictions == 2 && cache.collisions == LAB_PIPE_CACHE_WAYS);
    CHECK(lab_pipe_cache_probe(&cache, forced_key, &samples[1], &identity,
        &found) == LAB_PIPE_OK && !found);
    CHECK(lab_pipe_cache_probe(&cache, forced_key, &samples[2], &identity,
        &found) == LAB_PIPE_OK && found && identity == 52);
    puts("PASS pipeline state cache keeps round-robin replacement order");

    // Separate sets do not replace each other's entries.
    lab_pipe_cache_init(&cache);
    CHECK(lab_pipe_state_init(&state, 365, 31) == LAB_PIPE_OK);
    CHECK(lab_pipe_state_init(&other, 365, 32) == LAB_PIPE_OK);
    CHECK(lab_pipe_cache_put(&cache, 4, &state, 4, &hit) == LAB_PIPE_OK
        && !hit);
    CHECK(lab_pipe_cache_put(&cache, 5, &other, 5, &hit) == LAB_PIPE_OK
        && !hit);
    CHECK(lab_pipe_cache_probe(&cache, 4, &state, &identity, &found)
        == LAB_PIPE_OK && found && identity == 4);
    CHECK(lab_pipe_cache_probe(&cache, 5, &other, &identity, &found)
        == LAB_PIPE_OK && found && identity == 5);
    CHECK(lab_pipe_cache_put(&cache, 500, &state, 4, &hit) == LAB_PIPE_OK
        && hit);
    CHECK(cache.hits == 1 && cache.evictions == 0);

    // Repeated 100,000-state exercise with computed hash keys.
    unsigned checks_before = cache.hits;
    for (uint32_t i = 1; i <= 100000; ++i) {
        uint16_t len = sizes[i & 1u];
        CHECK(lab_pipe_state_init(&state, len, i * 7897u) == LAB_PIPE_OK);
        uint32_t key = lab_pipe_state_hash(&state);
        CHECK(lab_pipe_cache_put(&cache, key, &state, i, &hit)
            == LAB_PIPE_OK);
        CHECK(lab_pipe_cache_put(&cache, lab_pipe_state_hash(&state), &state,
            i, &hit) == LAB_PIPE_OK && hit);
    }
    CHECK(cache.hits >= checks_before + 100000);

    // Final collision, conflict and invalid-input checks report non-zero counts.
    CHECK(lab_pipe_state_init(&state, 352, 1234) == LAB_PIPE_OK);
    CHECK(lab_pipe_state_init(&other, 352, 5678) == LAB_PIPE_OK);
    CHECK(lab_pipe_cache_put(&cache, 13, &state, 2000, &hit) == LAB_PIPE_OK
        && !hit);
    CHECK(lab_pipe_cache_put(&cache, 13, &other, 2001, &hit) == LAB_PIPE_OK
        && !hit);
    CHECK(cache.collisions == 1);
    CHECK(lab_pipe_cache_put(&cache, 13, &other, 2002, &hit)
        == LAB_PIPE_CONFLICT && !hit);
    rejected++;
    CHECK(lab_pipe_cache_put(&cache, 13, &other, 2001, NULL)
        == LAB_PIPE_INVALID);
    rejected++;
    CHECK(cache.rejected == 2);

    printf("PASS pipeline state cache contract: sizes=2 slots=%u ways=%u "
        "hits=%u misses=%u inserts=%u collisions=%u evictions=%u rejected=%u\n",
        LAB_PIPE_CACHE_SLOTS, LAB_PIPE_CACHE_WAYS, cache.hits, cache.misses,
        cache.inserts, cache.collisions, cache.evictions, cache.rejected);
    return 0;
}
