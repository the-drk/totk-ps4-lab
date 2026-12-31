#include "gob_deswizzle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "gob deswizzle contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

typedef struct {
    uint32_t wb, hb, bpb, levels, bh_log2;
} Shape;

static uint32_t next_random(uint32_t *seed) {
    *seed = *seed * 1664525u + 1013904223u;
    return *seed;
}

int main(void) {
    LabGobLayout layout;
    unsigned rejected = 0;

    CHECK(lab_gob_layout(64, 64, 8, 4, 0, NULL) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(0, 64, 8, 4, 0, &layout) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(64, 0, 8, 4, 0, &layout) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(64, 64, 0, 4, 0, &layout) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(64, 64, 33, 1, 0, &layout) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(64, 64, 8, 0, 0, &layout) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(64, 64, 8, 17, 0, &layout) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(64, 64, 8, 4, 3, &layout) == LAB_GOB_INVALID);
    CHECK(lab_gob_layout(4, 4, 8, 4, 0, &layout) == LAB_GOB_INVALID);
    rejected += 9;
    puts("PASS GOB layout input validation");

    CHECK(lab_gob_layout(65, 40, 8, 1, 1, &layout) == LAB_GOB_OK);
    CHECK(layout.levels == 1 && layout.bpb == 8 && layout.level[0].offset == 0
        && layout.level[0].wb == 65 && layout.level[0].hb == 40
        && layout.level[0].bh_log2 == 1);
    CHECK(layout.level[0].bytes == 3 * 9 * 1024);
    CHECK(layout.layer_bytes == layout.level[0].bytes);
    puts("PASS GOB known strip sizing");

    const Shape shapes[] = {
        {320, 320, 8, 9, 0},
        {257, 193, 16, 7, 1},
        {512, 512, 8, 10, 2},
        {129, 69, 16, 5, 2},
        {64, 40, 32, 4, 1},
    };
    unsigned cases = 0, levels_done = 0, strips_done = 0;
    for (unsigned s = 0; s < sizeof(shapes) / sizeof(shapes[0]); s++) {
        const Shape shape = shapes[s];
        CHECK(lab_gob_layout(shape.wb, shape.hb, shape.bpb, shape.levels,
            shape.bh_log2, &layout) == LAB_GOB_OK);
        uint8_t *guest = malloc((size_t)layout.layer_bytes);
        CHECK(guest != NULL);
        uint32_t seed = 0x12345678u ^ shape.wb ^ (shape.hb << 8) ^ shape.bpb;
        for (uint64_t i = 0; i < layout.layer_bytes; i++)
            guest[i] = (uint8_t)(next_random(&seed) >> 24);

        for (uint32_t mip = 0; mip < layout.levels; mip++) {
            const LabGobLevel *level = &layout.level[mip];
            uint64_t row_bytes = (uint64_t)level->wb * layout.bpb;
            uint64_t linear_bytes = row_bytes * level->hb;
            if (mip + 1 < layout.levels)
                CHECK(level->offset + level->bytes <= layout.level[mip + 1].offset);
            uint64_t gob_cols = (row_bytes + LAB_GOB_GOB_ROW_BYTES - 1)
                / LAB_GOB_GOB_ROW_BYTES;
            uint64_t strip_rows = (uint64_t)LAB_GOB_GOB_ROWS << level->bh_log2;
            uint64_t strip_bytes = gob_cols * ((uint64_t)LAB_GOB_GOB_BYTES
                << level->bh_log2);
            uint64_t strips = ((uint64_t)level->hb + strip_rows - 1) / strip_rows;
            uint64_t level_end = mip + 1 < layout.levels
                ? layout.level[mip + 1].offset : layout.layer_bytes;
            CHECK(level->bytes == strips * strip_bytes);
            CHECK(level->offset <= level_end
                && strips * strip_bytes <= level_end - level->offset);

            uint8_t *whole = malloc((size_t)linear_bytes);
            uint8_t *by_strips = malloc((size_t)linear_bytes + 16);
            CHECK(whole != NULL && by_strips != NULL);
            memset(whole, 0x33, (size_t)linear_bytes);
            memset(by_strips, 0xCC, (size_t)linear_bytes);
            memset(by_strips + linear_bytes, 0xA5, 16);
            CHECK(lab_gob_deswizzle(guest + level->offset, whole,
                level->wb, level->hb, layout.bpb, level->bh_log2) == LAB_GOB_OK);
            for (uint64_t by = 0; by < strips; by++) {
                uint64_t yb0 = by * strip_rows;
                uint64_t shb = (uint64_t)level->hb - yb0;
                if (shb > strip_rows) shb = strip_rows;
                CHECK(lab_gob_deswizzle(guest + level->offset + by * strip_bytes,
                    by_strips + (size_t)(yb0 * row_bytes), level->wb,
                    (uint32_t)shb, layout.bpb, level->bh_log2) == LAB_GOB_OK);
                strips_done++;
            }
            CHECK(memcmp(whole, by_strips, (size_t)linear_bytes) == 0);
            for (unsigned guard = 0; guard < 16; guard++)
                CHECK(by_strips[linear_bytes + guard] == 0xA5);
            free(whole);
            free(by_strips);
            levels_done++;
        }
        free(guest);
        cases++;
    }
    puts("PASS GOB strip deswizzle matches whole-level conversion");

    uint8_t src[512] = {0}, dst[512] = {0};
    CHECK(lab_gob_deswizzle(NULL, dst, 8, 8, 8, 0) == LAB_GOB_INVALID);
    CHECK(lab_gob_deswizzle(src, NULL, 8, 8, 8, 0) == LAB_GOB_INVALID);
    CHECK(lab_gob_deswizzle(src, dst, 0, 8, 8, 0) == LAB_GOB_INVALID);
    CHECK(lab_gob_deswizzle(src, dst, 8, 0, 8, 0) == LAB_GOB_INVALID);
    CHECK(lab_gob_deswizzle(src, dst, 8, 8, 0, 0) == LAB_GOB_INVALID);
    CHECK(lab_gob_deswizzle(src, dst, 8, 8, 33, 0) == LAB_GOB_INVALID);
    CHECK(lab_gob_deswizzle(src, dst, 8, 8, 8, 3) == LAB_GOB_INVALID);
    rejected += 7;
    puts("PASS GOB deswizzle argument validation");

    printf("PASS gob deswizzle contract: cases=%u levels=%u strips=%u rejected=%u\n",
        cases, levels_done, strips_done, rejected);
    return 0;
}
