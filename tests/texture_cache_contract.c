#include "texture_cache.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "texture cache contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static int rect_eq(LabTextureRect r, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

int main(void) {
    LabTextureCache cache;
    LabTextureEntry *entry = NULL;
    LabTextureRect rects[LAB_TEXTURE_MAX_RECTS];
    uint32_t count = 0;

    lab_texture_cache_init(&cache);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 64, 64, 1, &entry)
        == LAB_TEXTURE_OK);
    CHECK(entry && entry->used && !entry->resident && entry->dirty_full);
    LabTextureEntry *same = NULL;
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 64, 64, 1, &same)
        == LAB_TEXTURE_OK && same == entry && cache.invalidations == 0);
    CHECK(lab_texture_cache_acquire(&cache, 0, 64, 64, 1, &same)
        == LAB_TEXTURE_INVALID && !same);
    CHECK(lab_texture_cache_acquire(NULL, 0x1000, 64, 64, 1, &same)
        == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 0, 64, 1, &same)
        == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 64, 0, 1, &same)
        == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, LAB_TEXTURE_MAX_DIM + 1, 64, 1, &same)
        == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 64, 64, 0, &same)
        == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 64, 64, LAB_TEXTURE_FORMAT_MAX + 1, &same)
        == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 64, 64, 1, NULL)
        == LAB_TEXTURE_INVALID);
    puts("PASS texture cache identity and invalid acquire");

    CHECK(lab_texture_cache_begin_use(&cache, 0x1000) == LAB_TEXTURE_PENDING);
    const LabTextureRect partial = {8, 8, 16, 16};
    CHECK(lab_texture_cache_store(&cache, 0x1000, &partial) == LAB_TEXTURE_OK);
    CHECK(entry->dirty_full && entry->dirty_count == 0);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, 1, NULL)
        == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, NULL, 1, &count)
        == LAB_TEXTURE_INVALID && count == 0);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, 1, &count)
        == LAB_TEXTURE_OK && count == 1 && rect_eq(rects[0], 0, 0, 64, 64));
    CHECK(entry->resident && !entry->dirty_full && !entry->dirty_count
        && cache.uploads == 1);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, 1, &count)
        == LAB_TEXTURE_OK && count == 0 && cache.uploads == 1);
    puts("PASS texture cache initial upload and clean reuse");

    CHECK(lab_texture_cache_begin_use(&cache, 0x1000) == LAB_TEXTURE_OK);
    CHECK(entry->in_flight);
    CHECK(lab_texture_cache_begin_use(&cache, 0x1000) == LAB_TEXTURE_BUSY);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, 1, &count)
        == LAB_TEXTURE_BUSY && count == 0);
    CHECK(lab_texture_cache_acquire(&cache, 0x1000, 64, 64, 2, &same)
        == LAB_TEXTURE_BUSY && !same);
    CHECK(lab_texture_cache_release(&cache, 0x1000) == LAB_TEXTURE_BUSY);
    CHECK(lab_texture_cache_store(&cache, 0x1000, &partial) == LAB_TEXTURE_OK);
    const LabTextureRect adjacent = {24, 8, 16, 16};
    CHECK(lab_texture_cache_store(&cache, 0x1000, &adjacent) == LAB_TEXTURE_OK);
    CHECK(entry->dirty_count == 1 && rect_eq(entry->dirty[0], 8, 8, 32, 16)
        && cache.dirty_merges == 1);
    CHECK(lab_texture_cache_end_use(&cache, 0x1000) == LAB_TEXTURE_OK);
    CHECK(!entry->in_flight);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, LAB_TEXTURE_MAX_RECTS, &count)
        == LAB_TEXTURE_OK && count == 1 && rect_eq(rects[0], 8, 8, 32, 16));
    CHECK(cache.uploads == 2 && !entry->dirty_count);
    puts("PASS texture cache dirty tracking under GPU flight");

    CHECK(lab_texture_cache_begin_use(&cache, 0x1000) == LAB_TEXTURE_OK);
    const LabTextureRect full = {0, 0, 64, 64};
    CHECK(lab_texture_cache_store(&cache, 0x1000, &full) == LAB_TEXTURE_OK);
    CHECK(entry->dirty_full && entry->dirty_count == 0);
    CHECK(lab_texture_cache_store(&cache, 0x1000, &partial) == LAB_TEXTURE_OK);
    CHECK(entry->dirty_full && entry->dirty_count == 0);
    CHECK(lab_texture_cache_end_use(&cache, 0x1000) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, 1, &count)
        == LAB_TEXTURE_OK && count == 1 && rect_eq(rects[0], 0, 0, 64, 64));
    CHECK(cache.uploads == 3);

    const LabTextureRect outside = {60, 0, 8, 8};
    const LabTextureRect huge = {0xfffffff0u, 0, 0xfffffff0u, 0xfffffff0u};
    CHECK(lab_texture_cache_store(&cache, 0x1000, &outside) == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_store(&cache, 0x1000, &huge) == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_store(&cache, 0x1000, NULL) == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_store(&cache, 0x9999, &partial) == LAB_TEXTURE_NOT_FOUND);
    CHECK(lab_texture_cache_upload(&cache, 0x9999, rects, 1, &count)
        == LAB_TEXTURE_NOT_FOUND && count == 0);
    const LabTextureRect corner = {0, 0, 8, 8};
    CHECK(lab_texture_cache_store(&cache, 0x1000, &corner) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, 0, &count)
        == LAB_TEXTURE_INVALID && count == 0 && entry->dirty_count == 1);
    CHECK(lab_texture_cache_upload(&cache, 0x1000, rects, 1, &count)
        == LAB_TEXTURE_OK && count == 1 && rect_eq(rects[0], 0, 0, 8, 8));
    CHECK(cache.uploads == 4);
    puts("PASS texture cache dirty full invalidation and rect validation");

    for (uintptr_t addr = 0x2000; addr <= 0x4000; addr += 0x1000)
        CHECK(lab_texture_cache_acquire(&cache, addr, 32, 32, 1, &entry)
            == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_acquire(&cache, 0x5000, 32, 32, 1, &entry)
        == LAB_TEXTURE_OK && cache.evictions == 1);
    CHECK(lab_texture_cache_acquire(&cache, 0x6000, 32, 32, 1, &entry)
        == LAB_TEXTURE_OK && cache.evictions == 2);
    for (uintptr_t addr = 0x3000; addr <= 0x6000; addr += 0x1000) {
        CHECK(lab_texture_cache_upload(&cache, addr, rects, 1, &count)
            == LAB_TEXTURE_OK && count == 1);
        CHECK(lab_texture_cache_begin_use(&cache, addr) == LAB_TEXTURE_OK);
    }
    CHECK(cache.uploads == 8);
    CHECK(lab_texture_cache_acquire(&cache, 0x7000, 64, 64, 1, &entry)
        == LAB_TEXTURE_FULL && !entry && cache.evictions == 2);
    CHECK(lab_texture_cache_end_use(&cache, 0x3000) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_end_use(&cache, 0x4000) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_end_use(&cache, 0x4000) == LAB_TEXTURE_PENDING);
    CHECK(lab_texture_cache_acquire(&cache, 0x7000, 64, 64, 1, &entry)
        == LAB_TEXTURE_OK && cache.evictions == 3);
    CHECK(lab_texture_cache_acquire(&cache, 0x7000, 16, 16, 2, &entry)
        == LAB_TEXTURE_OK && entry->width == 16 && entry->format == 2
        && entry->dirty_full && cache.invalidations == 1);
    CHECK(lab_texture_cache_release(&cache, 0x7000) == LAB_TEXTURE_OK);
    CHECK(cache.invalidations == 2);
    CHECK(lab_texture_cache_release(&cache, 0x7000) == LAB_TEXTURE_NOT_FOUND);
    CHECK(lab_texture_cache_acquire(&cache, 0x8000, 16, 16, 2, &entry)
        == LAB_TEXTURE_OK && cache.evictions == 3);
    CHECK(lab_texture_cache_end_use(&cache, 0x9999) == LAB_TEXTURE_NOT_FOUND);
    CHECK(lab_texture_cache_release(NULL, 0x8000) == LAB_TEXTURE_INVALID);
    CHECK(lab_texture_cache_begin_use(NULL, 0x8000) == LAB_TEXTURE_INVALID);
    puts("PASS texture cache eviction, stale geometry and release gating");

    printf("PASS texture cache contract: slots=%d rects=%d invalidated=%llu "
        "evicted=%llu dirty_merges=%llu uploads=%llu\n",
        LAB_TEXTURE_CACHE_SLOTS, LAB_TEXTURE_MAX_RECTS,
        (unsigned long long)cache.invalidations,
        (unsigned long long)cache.evictions,
        (unsigned long long)cache.dirty_merges,
        (unsigned long long)cache.uploads);
    return 0;
}
