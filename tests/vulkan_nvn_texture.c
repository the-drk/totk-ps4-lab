// Original fixture for the pinned NVN texture conversion and Vulkan upload.
#include "vulkan_nvn_texture.h"
#include "cfg.h"
#include "nvn_api.h"
#include <stdarg.h>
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

// Independent address oracle for these fixtures: two vertical GOBs per
// block, with a new block every sixteen storage rows.
static size_t tiled_offset(unsigned byte, unsigned row, unsigned gob_columns) {
    return ((row / 16) * gob_columns + byte / 64) * 1024 + (row / 8 % 2) * 512 +
        ((byte & 32) << 3) + ((row & 6) << 5) + ((byte & 16) << 1) +
        ((row & 1) << 4) + (byte & 15);
}

static size_t blocked_offset(unsigned byte, unsigned row) {
    return tiled_offset(byte, row, ROW_BYTES / 64);
}

static const nvn_texdesc replay_desc = {
    .target = NVN_TEXTURE_TARGET_2D_ARRAY, .format = NVN_FORMAT_RGBA8,
    .width = SIDE, .height = SIDE, .depth = 2, .levels = 1, .pkg_block_h = 2,
};

uint8_t *lab_nvn_replay_texture_create(const uint8_t *linear, size_t bytes) {
    CHECK(linear && bytes == LAYER_BYTES);
    nvn_texlayout layout;
    nvn_tex_layout(&replay_desc, &layout);
    CHECK(layout.size == 2 * LAYER_BYTES && layout.layer_size == LAYER_BYTES);
    CHECK(layout.layers == 2 && layout.tileH == 1 && layout.tileD == 0 && layout.bpb == 4);
    uint8_t *storage = malloc((size_t)layout.size);
    CHECK(storage);
    memset(storage, 0xA5, (size_t)layout.size);
    CHECK(nvn_swizzle(&replay_desc, 0, 1, linear, ROW_BYTES, storage) == 0);
    return storage;
}

// Use only the pinned frontend's texel entry points. The bounded fixture
// backend below supplies the storage path and checks the synthetic core lease.
void nvnp_nvnTextureReadTexels(Cpu *cpu);
void nvnp_nvnTextureReadTexelsStrided(Cpu *cpu);
void nvnp_nvnTextureWriteTexelsStrided(Cpu *cpu);

static _Thread_local unsigned frontend_calls, backend_calls;
static _Thread_local bool core_away;

void nvn_called(uint8_t *seen, const char *name) {
    CHECK(!core_away && (!strcmp(name, "nvnTextureReadTexels")
        || !strcmp(name, "nvnTextureReadTexelsStrided")
        || !strcmp(name, "nvnTextureWriteTexelsStrided")));
    *seen = 1;
    ++frontend_calls;
}

int kern_core_away(void) {
    CHECK(!core_away);
    core_away = true;
    return 1;
}

void kern_core_back(int *away) {
    CHECK(*away == 1 && core_away);
    core_away = false;
}

void rt_fatal(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    abort();
}

static void copy_box(const tex_t *texture, const view_t *view, const NVNcopyRegion *region,
    void *linear, uint64_t row, uint64_t image, bool read) {
    CHECK(core_away && view && view->set_layers && view->min_layer == 1);
    CHECK(region->zoffset == 0 && region->depth == 1);
    int block_width, block_height;
    const unsigned block_bytes = nvn_fmt_bpb(texture->d.format, &block_width, &block_height);
    CHECK(block_bytes && block_width > 0 && block_height > 0);
    CHECK(region->xoffset >= 0 && region->yoffset >= 0 && region->width > 0 && region->height > 0);
    CHECK(region->xoffset % block_width == 0 && region->yoffset % block_height == 0);
    CHECK(region->width % block_width == 0 && region->height % block_height == 0);
    const uint32_t width_bytes = (uint32_t)(region->width / block_width) * block_bytes;
    const uint32_t block_rows = (uint32_t)(region->height / block_height);
    CHECK(row >= width_bytes && image == row * block_rows);
    CHECK(nvn_texels_box(&texture->d, 0, view->min_layer,
        (uint32_t)(region->xoffset / block_width) * block_bytes,
        (uint32_t)(region->yoffset / block_height), 0, width_bytes, block_rows,
        texture->mem, linear, row, read) == 0);
    ++backend_calls;
}

static void read_texels(const tex_t *texture, const view_t *view, const NVNcopyRegion *region,
    uint8_t *dst, uint64_t row, uint64_t image) {
    copy_box(texture, view, region, dst, row, image, true);
}

typedef struct {
    tex_t texture;
    LabNvnDirtyCallback dirty;
    void *context;
} ReplayFrontendTexture;

static void write_texels(const tex_t *texture, const view_t *view, const NVNcopyRegion *region,
    const uint8_t *src, uint64_t row, uint64_t image) {
    copy_box(texture, view, region, (void *)src, row, image, false);
    const ReplayFrontendTexture *replay = (const ReplayFrontendTexture *)texture;
    if (replay->dirty) {
        const LabTextureRect rect = {(uint32_t)region->xoffset, (uint32_t)region->yoffset,
            (uint32_t)region->width, (uint32_t)region->height};
        replay->dirty(replay->context, &rect);
    }
}

const GfxBackend *gfx_backend(void) {
    static const GfxBackend backend = {.read_texels = read_texels, .write_texels = write_texels};
    return &backend;
}

static void frontend_copy_box(const nvn_texdesc *desc, uint8_t *storage, void *linear,
    size_t pitch, LabTextureRect rect, bool read, LabNvnDirtyCallback dirty, void *context) {
    int block_width, block_height;
    const unsigned block_bytes = nvn_fmt_bpb(desc->format, &block_width, &block_height);
    CHECK(block_bytes && block_width > 0 && block_height > 0);
    CHECK(storage && linear && rect.x < desc->width && rect.y < desc->height && rect.w && rect.h);
    CHECK(rect.w <= desc->width - rect.x && rect.h <= desc->height - rect.y);
    CHECK(rect.w % block_width == 0 && rect.h % block_height == 0);
    const size_t tight_pitch = rect.w / block_width * block_bytes;
    CHECK(pitch >= tight_pitch && pitch <= ROW_BYTES);
    CHECK(!read || !dirty);
    const ReplayFrontendTexture replay = {.texture = {.d = *desc, .mem = storage},
        .dirty = dirty, .context = context};
    const view_t view = {.set_layers = 1, .min_layer = 1, .nlayers = 1};
    const NVNcopyRegion region = {(int)rect.x, (int)rect.y, 0, (int)rect.w, (int)rect.h, 1};
    Cpu cpu = {.x = {(uintptr_t)&replay.texture, (uintptr_t)&view, (uintptr_t)&region,
        (uintptr_t)linear, pitch, pitch * (rect.h / block_height)}};
    frontend_calls = backend_calls = 0;
    if (!read) nvnp_nvnTextureWriteTexelsStrided(&cpu);
    else if (pitch == tight_pitch) nvnp_nvnTextureReadTexels(&cpu);
    else nvnp_nvnTextureReadTexelsStrided(&cpu);
    CHECK(frontend_calls == 1 && backend_calls == 1 && !core_away);
}

void lab_nvn_replay_texture_copy(uint8_t *storage, void *linear, size_t pitch,
    LabTextureRect rect, bool read, LabNvnDirtyCallback dirty, void *context) {
    frontend_copy_box(&replay_desc, storage, linear, pitch, rect, read, dirty, context);
}

void lab_nvn_texture_stage(void *staging, uint8_t *expected, size_t bytes) {
    uint8_t *storage = lab_nvn_replay_texture_create(expected, bytes);
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < ROW_BYTES; ++x)
            CHECK(storage[LAYER_BYTES + blocked_offset(x, y)] == expected[y * ROW_BYTES + x]);

    enum { X = LAB_TEXTURE_PATCH_X * 4, Y = LAB_TEXTURE_PATCH_Y,
        W = LAB_TEXTURE_PATCH_WIDTH * 4, H = LAB_TEXTURE_PATCH_HEIGHT };
    uint8_t update[W * H];
    for (unsigned i = 0; i < sizeof(update); ++i) update[i] = (uint8_t)(37 + 9 * i);
    lab_nvn_replay_texture_copy(storage, update, W,
        (LabTextureRect){X / 4, Y, W / 4, H}, false, NULL, NULL);
    for (unsigned y = 0; y < H; ++y)
        memcpy(expected + (Y + y) * ROW_BYTES + X, update + y * W, W);

    for (unsigned y = 0; y < SIDE; ++y) {
        for (unsigned x = 0; x < ROW_BYTES; ++x) {
            CHECK(storage[LAYER_BYTES + blocked_offset(x, y)] == expected[y * ROW_BYTES + x]);
            CHECK(storage[y * ROW_BYTES + x] == 0xA5);
        }
    }
    CHECK(nvn_deswizzle(&replay_desc, 0, 1, storage, staging, ROW_BYTES) == 0);
    CHECK(!memcmp(staging, expected, bytes));
    free(storage);
}

void lab_nvn_verify_render_target_writeback(const uint8_t *pixels, size_t pitch,
    uint32_t width, uint32_t height) {
    enum { GUEST_SENTINEL = 0x39, ROW_SENTINEL = 0xE3 };
    CHECK(width > 16 && width < SIDE && height > 16 && height < SIDE);
    CHECK(pitch > width * 4u && pitch <= ROW_BYTES);
    uint8_t *linear = malloc(LAYER_BYTES);
    uint8_t *returned = malloc(pitch * height);
    CHECK(linear && returned);
    memset(linear, GUEST_SENTINEL, LAYER_BYTES);
    uint8_t *storage = lab_nvn_replay_texture_create(linear, LAYER_BYTES);

    const LabTextureRect box = {0, 0, width, height};
    lab_nvn_replay_texture_copy(storage, (void *)pixels, pitch, box, false, NULL, NULL);
    memset(returned, ROW_SENTINEL, pitch * height);
    lab_nvn_replay_texture_copy(storage, returned, pitch, box, true, NULL, NULL);

    for (uint32_t y = 0; y < SIDE; ++y) {
        for (uint32_t x = 0; x < ROW_BYTES; ++x) {
            // The standalone graphics frame drew one yellow pixel at (0,0).
            // The remainder of the render target was cleared to opaque black.
            uint8_t expected = GUEST_SENTINEL;
            if (y < height && x < width * 4u)
                expected = (x % 4 == 3 || (y == 0 && x < 2)) ? 255 : 0;
            CHECK(storage[LAYER_BYTES + blocked_offset(x, y)] == expected);
            CHECK(storage[y * ROW_BYTES + x] == 0xA5);
            if (y < height && x < pitch) {
                const uint8_t row_expected = x < width * 4u ? expected : ROW_SENTINEL;
                CHECK(pixels[y * pitch + x] == row_expected);
                CHECK(returned[y * pitch + x] == row_expected);
            }
        }
    }
    free(storage);
    free(returned);
    free(linear);
}

void lab_nvn_roundtrip_bc1_writeback(uint8_t *pixels, size_t pitch, LabTextureRect box,
    const uint8_t *encoded_reference) {
    enum { BLOCK = 4, BLOCK_BYTES = 8, BC_ROWS = SIDE / BLOCK,
        BC_ROW_BYTES = BC_ROWS * BLOCK_BYTES, BC_LAYER_BYTES = BC_ROWS * BC_ROW_BYTES,
        GUEST_SENTINEL = 0x39, OTHER_LAYER_SENTINEL = 0xA5, ROW_SENTINEL = 0xE3 };
    nvn_texdesc desc = replay_desc;
    desc.format = NVN_FORMAT_RGBA_DXT1;
    nvn_texlayout layout;
    nvn_tex_layout(&desc, &layout);
    CHECK(layout.size == 2 * BC_LAYER_BYTES && layout.layer_size == BC_LAYER_BYTES);
    CHECK(layout.tileH == 1 && layout.layers == 2 && layout.bpb == BLOCK_BYTES);
    const size_t byte_x = box.x / BLOCK * BLOCK_BYTES, row_y = box.y / BLOCK;
    const size_t width_bytes = box.w / BLOCK * BLOCK_BYTES, height = box.h / BLOCK;
    CHECK(pitch > width_bytes && pitch <= BC_ROW_BYTES && height <= BC_ROWS);
    uint8_t storage[2 * BC_LAYER_BYTES], returned[BC_LAYER_BYTES];
    memset(storage, OTHER_LAYER_SENTINEL, BC_LAYER_BYTES);
    memset(storage + BC_LAYER_BYTES, GUEST_SENTINEL, BC_LAYER_BYTES);
    frontend_copy_box(&desc, storage, pixels, pitch, box, false, NULL, NULL);
    memset(returned, ROW_SENTINEL, pitch * height);
    frontend_copy_box(&desc, storage, returned, pitch, box, true, NULL, NULL);
    for (size_t y = 0; y < BC_ROWS; ++y) {
        for (size_t x = 0; x < BC_ROW_BYTES; ++x) {
            const bool dirty = y >= row_y && y < row_y + height &&
                x >= byte_x && x < byte_x + width_bytes;
            const uint8_t expected = dirty ? encoded_reference[y * BC_ROW_BYTES + x] : GUEST_SENTINEL;
            CHECK(storage[BC_LAYER_BYTES + tiled_offset(x, y, BC_ROW_BYTES / 64)] == expected);
            CHECK(storage[y * BC_ROW_BYTES + x] == OTHER_LAYER_SENTINEL);
        }
    }
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < pitch; ++x) {
            const uint8_t expected = x < width_bytes
                ? encoded_reference[(row_y + y) * BC_ROW_BYTES + byte_x + x] : ROW_SENTINEL;
            CHECK(pixels[y * pitch + x] == expected);
            CHECK(returned[y * pitch + x] == expected);
        }
    }
    memcpy(pixels, returned, pitch * height);
}

// Roundtrip every layer through the pinned block-linear converter. Use a
// separate output so a missing read cannot pass by retaining the input.
void lab_nvn_layered_blocks(uint8_t *pixels, unsigned block_bytes) {
    nvn_texdesc desc = replay_desc;
    desc.width = 9;
    desc.height = 5;
    desc.depth = 3;
    desc.format = block_bytes == 8 ? NVN_FORMAT_RGBA_DXT1 : NVN_FORMAT_RGBA_DXT5;
    nvn_texlayout layout;
    nvn_tex_layout(&desc, &layout);
    CHECK(layout.layers == 3 && layout.bpb == block_bytes);
    CHECK(layout.layer_size && layout.size == 3 * layout.layer_size && layout.size <= 16384);
    uint8_t *storage = malloc(layout.size);
    CHECK(storage);
    memset(storage, 0x37, layout.size);
    for (unsigned i = 0; i < 3; ++i)
        CHECK(!nvn_texels_box(&desc, 0, i, 0, 0, 0, 3 * block_bytes, 2,
            storage, pixels + i * 256, 64, false));
    uint8_t result[768];
    memset(result, 0xa5, sizeof(result));
    for (unsigned i = 0; i < 3; ++i)
        CHECK(!nvn_texels_box(&desc, 0, i, 0, 0, 0, 3 * block_bytes, 2,
            storage, result + i * 256, 64, true));
    CHECK(!memcmp(result, pixels, sizeof(result)));
    free(storage);
}
