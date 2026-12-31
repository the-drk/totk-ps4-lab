// Original fixture for the pinned NVN texture conversion and Vulkan upload.
#include "vulkan_nvn_texture.h"
#include "cfg.h"
#include "tex.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "NVN texture fixture line %d: %s\n", __LINE__, #expr); abort(); \
} } while (0)

enum { SIDE = 64, ROW_BYTES = SIDE * 4, LAYER_BYTES = SIDE * ROW_BYTES };

const char *cfg_get(const char *name) {
    CHECK(!strcmp(name, "TOTK_MINIMAL_LAYOUT"));
    return NULL;
}

// Independent address oracle for this fixed 2D fixture: four GOB columns,
// two GOBs per block, and one block every sixteen rows.
static size_t blocked_offset(unsigned byte, unsigned row) {
    return ((row / 16) * 4 + byte / 64) * 1024 + (row / 8 % 2) * 512 +
        ((byte & 32) << 3) + ((row & 6) << 5) + ((byte & 16) << 1) +
        ((row & 1) << 4) + (byte & 15);
}

void lab_nvn_texture_stage(void *staging, uint8_t *expected, size_t bytes) {
    CHECK(bytes == LAYER_BYTES);
    nvn_texdesc desc = {.target = NVN_TEXTURE_TARGET_2D_ARRAY, .format = NVN_FORMAT_RGBA8,
        .width = SIDE, .height = SIDE, .depth = 2, .levels = 1, .pkg_block_h = 2};
    nvn_texlayout layout;
    nvn_tex_layout(&desc, &layout);
    CHECK(layout.size == 2 * LAYER_BYTES && layout.layer_size == LAYER_BYTES);
    CHECK(layout.layers == 2 && layout.tileH == 1 && layout.tileD == 0 && layout.bpb == 4);
    uint8_t *storage = malloc((size_t)layout.size);
    CHECK(storage);
    memset(storage, 0xA5, (size_t)layout.size);
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < ROW_BYTES; ++x)
            storage[LAYER_BYTES + blocked_offset(x, y)] = expected[y * ROW_BYTES + x];

    enum { X = LAB_TEXTURE_PATCH_X * 4, Y = LAB_TEXTURE_PATCH_Y,
        W = LAB_TEXTURE_PATCH_WIDTH * 4, H = LAB_TEXTURE_PATCH_HEIGHT };
    uint8_t update[W * H];
    for (unsigned i = 0; i < sizeof(update); ++i) update[i] = (uint8_t)(37 + 9 * i);
    CHECK(nvn_texels_box(&desc, 0, 1, X, Y, 0, W, H, storage, update, W, 0) == 0);
    for (unsigned y = 0; y < H; ++y)
        memcpy(expected + (Y + y) * ROW_BYTES + X, update + y * W, W);

    for (unsigned y = 0; y < SIDE; ++y) {
        for (unsigned x = 0; x < ROW_BYTES; ++x) {
            CHECK(storage[LAYER_BYTES + blocked_offset(x, y)] == expected[y * ROW_BYTES + x]);
            CHECK(storage[y * ROW_BYTES + x] == 0xA5);
        }
    }
    CHECK(nvn_deswizzle(&desc, 0, 1, storage, staging, ROW_BYTES) == 0);
    CHECK(!memcmp(staging, expected, bytes));
    free(storage);
}
