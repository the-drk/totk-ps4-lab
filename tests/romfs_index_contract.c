#include "romfs_index.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "romfs index contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

enum { BACKING_BYTES = 128, GENERATION = 7, NEXT_GENERATION = 8 };

static uint8_t backing[BACKING_BYTES];
static uint8_t out[LAB_ROMFS_MAX_DATA];

static void fill_backing(uint8_t salt) {
    for (unsigned i = 0; i < sizeof(backing); ++i)
        backing[i] = (uint8_t)((i * 29u + salt) ^ (i >> 1));
}

static int expect_read(const LabRomfsIndex *index, uint64_t generation,
    const char *path, unsigned offset, unsigned size) {
    size_t bytes = 0;
    if (lab_romfs_index_read(index, backing, sizeof(backing), generation, path,
        out, sizeof(out), &bytes) != LAB_ROMFS_OK)
        return 0;
    if (bytes != size || memcmp(out, backing + offset, size) != 0) return 0;
    for (size_t i = bytes; i < sizeof(out); ++i)
        if (out[i] != 0) return 0;
    return 1;
}

int main(void) {
    fill_backing(3);
    const LabRomfsSourceEntry sources[] = {
        {"res/start.bin", 0, 16},
        {"res/table.bin", 32, 24},
        {"res/long/path/name/fits/31bytex", 80, 8},
    };
    const char overlong_path[] =
        "res/path/that/is/longer/than/the/limit";
    _Static_assert(sizeof(overlong_path) - 1 > LAB_ROMFS_MAX_PATH,
        "overlong path fixture must exceed the limit");
    LabRomfsIndex index;
    memset(&index, 0, sizeof(index));
    unsigned rejected = 0;
    unsigned stale = 0;

    // Empty state and argument checks.
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing), GENERATION,
        "res/start.bin", out, sizeof(out), NULL) == LAB_ROMFS_INVALID);
    CHECK(lab_romfs_index_invalidate(&index) == LAB_ROMFS_INVALID);
    CHECK(lab_romfs_index_build(NULL, backing, sizeof(backing), GENERATION,
        sources, 1) == LAB_ROMFS_INVALID);
    CHECK(lab_romfs_index_build(&index, NULL, sizeof(backing), GENERATION,
        sources, 1) == LAB_ROMFS_INVALID);
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), 0,
        sources, 1) == LAB_ROMFS_INVALID);
    rejected += 5;
    puts("PASS romfs index initial state and argument checks");

    // Malformed source tables are rejected and clear the index.
    LabRomfsSourceEntry too_many[LAB_ROMFS_MAX_FILES + 1];
    for (unsigned i = 0; i < LAB_ROMFS_MAX_FILES + 1; ++i)
        too_many[i] = (LabRomfsSourceEntry){"f", 0, 1};
    const LabRomfsSourceEntry duplicate[] = {
        {"dup", 0, 8},
        {"dup", 16, 8},
    };
    const LabRomfsSourceEntry overlap[] = {
        {"a", 0, 10},
        {"b", 8, 4},
    };
    const LabRomfsSourceEntry range[] = {{"range", 120, 16}};
    const LabRomfsSourceEntry empty[] = {{"", 0, 4}};
    const LabRomfsSourceEntry zero[] = {{"zero", 0, 0}};
    const LabRomfsSourceEntry huge[] = {{"huge", 0, LAB_ROMFS_MAX_DATA + 1}};
    const LabRomfsSourceEntry long_path[] = {{overlong_path, 0, 4}};
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        too_many, 0) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        too_many, LAB_ROMFS_MAX_FILES + 1) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        duplicate, 2) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        overlap, 2) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        range, 1) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        empty, 1) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        zero, 1) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        huge, 1) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        long_path, 1) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(!index.built && index.count == 0 && index.builds == 0);
    puts("PASS romfs index rejects malformed source tables");

    // Build and verify every indexed read against the backing bytes.
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing), GENERATION,
        sources, 3) == LAB_ROMFS_OK);
    CHECK(index.built && index.count == 3 && index.builds == 1);
    CHECK(expect_read(&index, GENERATION, sources[0].path, 0, 16));
    CHECK(expect_read(&index, GENERATION, sources[1].path, 32, 24));
    CHECK(expect_read(&index, GENERATION, sources[2].path, 80, 8));
    memset(out, 0xAA, sizeof(out));
    size_t bytes = 9;
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing), GENERATION,
        "res/missing.bin", out, sizeof(out), &bytes) == LAB_ROMFS_NOT_FOUND);
    CHECK(bytes == 0 && out[0] == 0xAA);
    rejected++;
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing), GENERATION,
        overlong_path, out, sizeof(out), &bytes) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing), GENERATION,
        sources[0].path, out, 4, &bytes) == LAB_ROMFS_INVALID);
    rejected++;
    CHECK(bytes == 0);
    puts("PASS romfs index serves synthetic resources and checks bounds");

    // A small caller buffer can still prefetch the larger next entry.
    CHECK(lab_romfs_index_read_cached(&index, backing, sizeof(backing), GENERATION,
        sources[0].path, out, 16, &bytes) == LAB_ROMFS_OK);
    CHECK(bytes == 16 && !memcmp(out, backing, bytes));
    CHECK(index.cache.prefetched_bytes == 24 && index.cache.backing_reads == 2);
    CHECK(lab_romfs_index_read_cached(&index, backing, sizeof(backing), GENERATION,
        sources[1].path, out, sizeof(out), &bytes) == LAB_ROMFS_OK);
    CHECK(bytes == 24 && !memcmp(out, backing + 32, bytes) && out[24] == 0);
    CHECK(index.cache.hits == 1 && lab_resource_cache_retained(&index.cache) == 40);
    memset(out, 0xAA, sizeof(out));
    CHECK(lab_romfs_index_read_cached(&index, backing, sizeof(backing), NEXT_GENERATION,
        sources[1].path, out, sizeof(out), &bytes) == LAB_ROMFS_STALE);
    CHECK(!bytes && out[0] == 0xAA && index.cache.hits == 1);

    // A changed backing byte fails the indexed checksum.
    backing[33] ^= 0x20;
    CHECK(lab_romfs_index_read_cached(&index, backing, sizeof(backing), GENERATION,
        sources[1].path, out, sizeof(out), &bytes) == LAB_ROMFS_CORRUPT);
    CHECK(!bytes && out[0] == 0xAA && index.cache.hits == 1);
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing), GENERATION,
        sources[1].path, out, sizeof(out), &bytes) == LAB_ROMFS_CORRUPT);
    CHECK(bytes == 0);
    rejected++;
    backing[33] ^= 0x20;
    CHECK(expect_read(&index, GENERATION, sources[1].path, 32, 24));
    puts("PASS romfs index detects changed backing data");

    // A new source generation invalidates the old index until rebuild.
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing),
        NEXT_GENERATION, sources[0].path, out, sizeof(out), &bytes)
        == LAB_ROMFS_STALE);
    CHECK(bytes == 0);
    stale++;
    fill_backing(91);
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing),
        NEXT_GENERATION, sources, 3) == LAB_ROMFS_OK);
    CHECK(!index.cache.hits && !lab_resource_cache_retained(&index.cache));
    CHECK(lab_resource_cache_reclaim(&index.cache, 16) == 0);
    CHECK(lab_romfs_index_read_cached(&index, backing, sizeof(backing), NEXT_GENERATION,
        sources[0].path, out, sizeof(out), &bytes) == LAB_ROMFS_OK);
    CHECK(bytes == 16 && !memcmp(out, backing, bytes) && index.cache.misses == 1);
    CHECK(lab_resource_cache_retained(&index.cache) == 16 && !index.cache.prefetched_bytes);
    CHECK(index.builds == 2 && expect_read(&index, NEXT_GENERATION,
        sources[0].path, 0, 16));
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing), GENERATION,
        sources[0].path, out, sizeof(out), &bytes) == LAB_ROMFS_STALE);
    rejected++;
    stale++;
    puts("PASS romfs index invalidates on source generation change");

    // Explicit invalidation requires a rebuild before any read.
    CHECK(lab_romfs_index_invalidate(&index) == LAB_ROMFS_OK);
    CHECK(!index.built && index.count == 0);
    CHECK(!lab_resource_cache_retained(&index.cache));
    CHECK(lab_romfs_index_read_cached(&index, backing, sizeof(backing), NEXT_GENERATION,
        sources[0].path, out, sizeof(out), &bytes) == LAB_ROMFS_INVALID);
    CHECK(lab_romfs_index_read(&index, backing, sizeof(backing),
        NEXT_GENERATION, sources[0].path, out, sizeof(out), &bytes)
        == LAB_ROMFS_INVALID);
    CHECK(bytes == 0);
    rejected++;
    CHECK(lab_romfs_index_build(&index, backing, sizeof(backing),
        NEXT_GENERATION, sources, 3) == LAB_ROMFS_OK);
    CHECK(expect_read(&index, NEXT_GENERATION, sources[2].path, 80, 8));
    printf("PASS romfs index contract: files=3 rejected=%u stale=%u rebuilds=%u\n",
        rejected, stale, index.builds);
    return 0;
}
