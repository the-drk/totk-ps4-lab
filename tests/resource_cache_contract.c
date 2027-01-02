#include "resource_cache.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "resource cache contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

enum { RESOURCES = 8, ENTRY_BYTES = 16, BUILD = 0x143, OTHER_BUILD = 0x121 };

static uint8_t backing[RESOURCES * ENTRY_BYTES];

static void fill_backing(void) {
    for (unsigned i = 0; i < sizeof(backing); ++i)
        backing[i] = (uint8_t)((i * 37u + 11u) ^ (i >> 2));
}

static void build_manifest(LabResourceManifest *manifest, LabResourceEntry *entries) {
    for (unsigned i = 0; i < RESOURCES; ++i) {
        entries[i] = (LabResourceEntry){100u + i, (uint64_t)i * ENTRY_BYTES,
            ENTRY_BYTES, lab_resource_checksum(backing + i * ENTRY_BYTES, ENTRY_BYTES)};
    }
    *manifest = (LabResourceManifest){BUILD, entries, RESOURCES};
}

static int expect_resource(const uint8_t *out, unsigned id) {
    return out[0] == backing[id * ENTRY_BYTES] ? 0 : 1;
}

int main(void) {
    fill_backing();
    LabResourceEntry entries[RESOURCES];
    LabResourceManifest manifest;
    build_manifest(&manifest, entries);

    LabResourceCache cache;
    uint8_t out[LAB_RESOURCE_MAX_ENTRY];
    lab_resource_cache_init(&cache, BUILD, LAB_RESOURCE_READ_ONE, LAB_RESOURCE_MAX_CAPACITY);
    CHECK(lab_resource_cache_retained(&cache) == 0);

    // Stale manifests are rejected before any backing read or cache change.
    CHECK(lab_resource_read(&cache, OTHER_BUILD, &manifest, backing, sizeof(backing),
        100, out, sizeof(out)) == LAB_RESOURCE_STALE);
    CHECK(lab_resource_read(&cache, BUILD, &manifest, backing, sizeof(backing),
        99, out, sizeof(out)) == LAB_RESOURCE_NOT_FOUND);
    CHECK(cache.backing_reads == 0 && lab_resource_cache_retained(&cache) == 0);
    puts("PASS resource manifest rejects stale build and unknown id");

    // Bounds and checksum checks reject bad entries without modifying output.
    memset(out, 0xAA, sizeof(out));
    LabResourceEntry bad[] = {
        {200, (uint64_t)sizeof(backing), ENTRY_BYTES, 0},
        {201, 0, LAB_RESOURCE_MAX_ENTRY + 1, 0},
        {202, 0, 0, 0},
        {203, (uint64_t)sizeof(backing) - 4, ENTRY_BYTES, 0},
    };
    LabResourceManifest bad_manifest = {BUILD, bad, 4};
    CHECK(lab_resource_read(&cache, BUILD, &bad_manifest, backing, sizeof(backing),
        200, out, sizeof(out)) == LAB_RESOURCE_RANGE);
    CHECK(lab_resource_read(&cache, BUILD, &bad_manifest, backing, sizeof(backing),
        201, out, sizeof(out)) == LAB_RESOURCE_INVALID);
    CHECK(lab_resource_read(&cache, BUILD, &bad_manifest, backing, sizeof(backing),
        202, out, sizeof(out)) == LAB_RESOURCE_INVALID);
    CHECK(lab_resource_read(&cache, BUILD, &bad_manifest, backing, sizeof(backing),
        203, out, sizeof(out)) == LAB_RESOURCE_RANGE);
    CHECK(out[0] == 0xAA && cache.backing_reads == 0);
    uint8_t small[4];
    CHECK(lab_resource_read(&cache, BUILD, &manifest, backing, sizeof(backing),
        100, small, sizeof(small)) == LAB_RESOURCE_INVALID);
    puts("PASS resource index checks entry bounds and output capacity");

    // A changed backing byte fails the build-bound checksum and is not cached.
    backing[ENTRY_BYTES + 3] ^= 0x40;
    CHECK(lab_resource_read(&cache, BUILD, &manifest, backing, sizeof(backing),
        101, out, sizeof(out)) == LAB_RESOURCE_MISMATCH);
    CHECK(cache.backing_reads == 0 && lab_resource_cache_retained(&cache) == 0);
    backing[ENTRY_BYTES + 3] ^= 0x40;
    for (unsigned i = 0; i < RESOURCES; ++i) {
        CHECK(lab_resource_read(&cache, BUILD, &manifest, backing, sizeof(backing),
            100u + i, out, sizeof(out)) == LAB_RESOURCE_OK);
        CHECK(memcmp(out, backing + i * ENTRY_BYTES, ENTRY_BYTES) == 0);
    }
    CHECK(cache.misses == RESOURCES && cache.hits == 0);
    CHECK(cache.backing_reads == RESOURCES
        && cache.backing_bytes == (uint64_t)RESOURCES * ENTRY_BYTES);
    CHECK(lab_resource_cache_retained(&cache)
        == RESOURCES * ENTRY_BYTES);
    puts("PASS resource replay verifies every read against the backing file");

    // Compare read-ahead policies on a strided sequence with a small cache.
    const uint32_t small_capacity = ENTRY_BYTES * 4;
    const unsigned stride_ids[] = {100, 102, 104, 106};
    LabResourceCache one, ahead;
    lab_resource_cache_init(&one, BUILD, LAB_RESOURCE_READ_ONE, small_capacity);
    lab_resource_cache_init(&ahead, BUILD, LAB_RESOURCE_READ_AHEAD, small_capacity);
    for (unsigned i = 0; i < sizeof(stride_ids) / sizeof(*stride_ids); ++i) {
        CHECK(lab_resource_read(&one, BUILD, &manifest, backing, sizeof(backing),
            stride_ids[i], out, sizeof(out)) == LAB_RESOURCE_OK);
        CHECK(expect_resource(out, stride_ids[i] - 100u) == 0);
        CHECK(lab_resource_read(&ahead, BUILD, &manifest, backing, sizeof(backing),
            stride_ids[i], out, sizeof(out)) == LAB_RESOURCE_OK);
        CHECK(expect_resource(out, stride_ids[i] - 100u) == 0);
    }
    CHECK(one.backing_bytes == (uint64_t)4 * ENTRY_BYTES);
    CHECK(ahead.prefetched_bytes > 0
        && ahead.backing_bytes > one.backing_bytes);
    CHECK(one.hits == 0 && ahead.hits == 0);
    puts("PASS resource read-ahead comparison measures extra strided reads");

    // Learn the non-sequential trace twice, reclaim bytes between runs,
    // then measure one cold replay against the demand-only policy above.
    LabResourceCache learned;
    lab_resource_cache_init(&learned, BUILD, LAB_RESOURCE_LEARN_ORDER, 4 * ENTRY_BYTES);
    for (unsigned pass = 0; pass < 3; ++pass) {
        uint64_t start_bytes = learned.backing_bytes, misses = learned.misses;
        for (unsigned i = 0; i < 4; ++i) {
            CHECK(lab_resource_read(&learned, BUILD, &manifest, backing, sizeof(backing),
                stride_ids[i], out, sizeof(out)) == LAB_RESOURCE_OK);
            CHECK(!memcmp(out, backing + 2 * i * ENTRY_BYTES, ENTRY_BYTES));
        }
        CHECK(learned.backing_bytes - start_bytes == one.backing_bytes);
        CHECK(learned.misses - misses == (pass == 2 ? 1u : 4u));
        lab_resource_sequence_end(&learned);
        CHECK(lab_resource_cache_reclaim(&learned, 0) == 4 * ENTRY_BYTES);
        lab_resource_cache_reclaim(&learned, 4 * ENTRY_BYTES);
    }
    CHECK(learned.useful_prefetch_bytes == 48 && learned.prefetched_bytes == 48);
    CHECK(learned.wasted_prefetch_bytes == 0);
    // Damage to a prediction must not poison the successful demand read.
    backing[2 * ENTRY_BYTES] ^= 1;
    CHECK(lab_resource_read(&learned, BUILD, &manifest, backing, sizeof(backing),
        100, out, sizeof(out)) == LAB_RESOURCE_OK && learned.prefetched_bytes == 48);
    CHECK(lab_resource_read(&learned, BUILD, &manifest, backing, sizeof(backing),
        102, out, sizeof(out)) == LAB_RESOURCE_MISMATCH);
    backing[2 * ENTRY_BYTES] ^= 1;
    // A cache hit may drive a prediction. A divergent successor wastes one entry.
    CHECK(lab_resource_read(&learned, BUILD, &manifest, backing, sizeof(backing),
        100, out, sizeof(out)) == LAB_RESOURCE_OK && learned.prefetched_bytes == 64);
    CHECK(lab_resource_read(&learned, BUILD, &manifest, backing, sizeof(backing),
        107, out, sizeof(out)) == LAB_RESOURCE_OK);
    CHECK(lab_resource_cache_reclaim(&learned, 0) == 48 && learned.wasted_prefetch_bytes == 16);
    lab_resource_sequence_end(&learned);
    lab_resource_cache_reclaim(&learned, 16);
    CHECK(lab_resource_read(&learned, BUILD, &manifest, backing, sizeof(backing),
        102, out, sizeof(out)) == LAB_RESOURCE_OK && learned.prefetched_bytes == 64);
    CHECK(lab_resource_cache_retained(&learned) == 16);
    lab_resource_cache_init(&learned, OTHER_BUILD, LAB_RESOURCE_LEARN_ORDER, 64);
    LabResourceManifest updated = {OTHER_BUILD, entries, RESOURCES};
    CHECK(lab_resource_read(&learned, OTHER_BUILD, &updated, backing, sizeof(backing),
        102, out, sizeof(out)) == LAB_RESOURCE_OK && learned.prefetched_bytes == 0);
    puts("PASS learned read order: cold_misses=4 replay_misses=1 useful=48 divergent_waste=16");

    // Sequential replay: read-ahead turns later requests into cache hits.
    LabResourceCache seq_one, seq_ahead;
    lab_resource_cache_init(&seq_one, BUILD, LAB_RESOURCE_READ_ONE, small_capacity);
    lab_resource_cache_init(&seq_ahead, BUILD, LAB_RESOURCE_READ_AHEAD, small_capacity);
    for (unsigned i = 0; i < RESOURCES; ++i) {
        CHECK(lab_resource_read(&seq_one, BUILD, &manifest, backing, sizeof(backing),
            100u + i, out, sizeof(out)) == LAB_RESOURCE_OK);
        CHECK(memcmp(out, backing + i * ENTRY_BYTES, ENTRY_BYTES) == 0);
        CHECK(lab_resource_read(&seq_ahead, BUILD, &manifest, backing, sizeof(backing),
            100u + i, out, sizeof(out)) == LAB_RESOURCE_OK);
        CHECK(memcmp(out, backing + i * ENTRY_BYTES, ENTRY_BYTES) == 0);
    }
    CHECK(seq_one.hits == 0 && seq_ahead.hits > 0);
    CHECK(seq_ahead.misses < seq_one.misses);
    puts("PASS resource sequential replay reports cache hits with read-ahead");

    // Slot exhaustion can occur with most of the byte budget still free.
    LabResourceEntry tiny[LAB_RESOURCE_CACHE_SLOTS + 2];
    const LabResourceManifest crowded = {BUILD, tiny, LAB_RESOURCE_CACHE_SLOTS + 2};
    for (unsigned i = 0; i < crowded.count; ++i)
        tiny[i] = (LabResourceEntry){i, i, 1, lab_resource_checksum(backing + i, 1)};
    lab_resource_cache_init(&cache, BUILD, LAB_RESOURCE_READ_AHEAD, 16);
    for (unsigned i = 0; i < LAB_RESOURCE_CACHE_SLOTS; i += 2)
        CHECK(lab_resource_read(&cache, BUILD, &crowded, backing, sizeof(backing),
            i, out, 1) == LAB_RESOURCE_OK);
    CHECK(cache.prefetched_bytes == 4 && cache.backing_reads == 8);
    for (unsigned i = 0; i < 2; ++i) {
        CHECK(lab_resource_read(&cache, BUILD, &crowded, backing, sizeof(backing),
            8, out, 1) == LAB_RESOURCE_OK && out[0] == backing[8]);
    }
    CHECK(cache.evictions == 1 && cache.hits == 1 && cache.backing_reads == 9);
    CHECK(cache.prefetched_bytes == 4 && lab_resource_cache_retained(&cache) == 8);

    // Growing an existing ID must respect the byte limit, even for a bypass.
    tiny[8] = (LabResourceEntry){8, 8, 14, lab_resource_checksum(backing + 8, 14)};
    CHECK(lab_resource_read(&cache, BUILD, &crowded, backing, sizeof(backing),
        8, out, sizeof(out)) == LAB_RESOURCE_OK && !memcmp(out, backing + 8, 14));
    CHECK(lab_resource_cache_retained(&cache) == 16);
    tiny[8] = (LabResourceEntry){8, 8, 17, lab_resource_checksum(backing + 8, 17)};
    CHECK(lab_resource_read(&cache, BUILD, &crowded, backing, sizeof(backing),
        8, out, sizeof(out)) == LAB_RESOURCE_OK && !memcmp(out, backing + 8, 17));
    CHECK(lab_resource_cache_retained(&cache) <= 16);
    puts("PASS resource slot pressure, replacement growth and oversized bypass");

    // Shrink the cache under pressure and verify retained bytes and re-reads.
    LabResourceCache pressure;
    lab_resource_cache_init(&pressure, BUILD, LAB_RESOURCE_READ_ONE,
        LAB_RESOURCE_MAX_CAPACITY);
    for (unsigned i = 0; i < 5; ++i) {
        CHECK(lab_resource_read(&pressure, BUILD, &manifest, backing, sizeof(backing),
            100u + i, out, sizeof(out)) == LAB_RESOURCE_OK);
        CHECK(memcmp(out, backing + i * ENTRY_BYTES, ENTRY_BYTES) == 0);
    }
    uint32_t before = lab_resource_cache_retained(&pressure);
    uint64_t reclaimed = lab_resource_cache_reclaim(&pressure, ENTRY_BYTES * 2);
    uint32_t after = lab_resource_cache_retained(&pressure);
    CHECK(before == 5 * ENTRY_BYTES);
    CHECK(reclaimed == before - after && after <= ENTRY_BYTES * 2);
    CHECK(after == ENTRY_BYTES * 2 && pressure.evictions == 3);
    // Evicted entries read correctly again and the cache stays bounded.
    for (unsigned i = 0; i < 5; ++i) {
        CHECK(lab_resource_read(&pressure, BUILD, &manifest, backing, sizeof(backing),
            100u + i, out, sizeof(out)) == LAB_RESOURCE_OK);
        CHECK(memcmp(out, backing + i * ENTRY_BYTES, ENTRY_BYTES) == 0);
        CHECK(lab_resource_cache_retained(&pressure) <= ENTRY_BYTES * 2);
    }
    CHECK(lab_resource_cache_retained(&pressure) == ENTRY_BYTES * 2);
    printf("PASS resource cache reclaim: before=%u after=%u reclaimed=%llu evictions=%llu\n",
        before, after, (unsigned long long)reclaimed,
        (unsigned long long)pressure.evictions);
    printf("resource_cache_contract: policy_none_bytes=%llu policy_ahead_bytes=%llu "
        "retained_limit=%u\n",
        (unsigned long long)one.backing_bytes, (unsigned long long)ahead.backing_bytes,
        after);
    return 0;
}
