#ifndef LAB_VULKAN_NVN_TEXTURE_H
#define LAB_VULKAN_NVN_TEXTURE_H

#include "texture_cache.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The rectangle crosses a GOB-column boundary and a block-row boundary.
enum {
    LAB_TEXTURE_PATCH_X = 15,
    LAB_TEXTURE_PATCH_Y = 15,
    LAB_TEXTURE_PATCH_WIDTH = 3,
    LAB_TEXTURE_PATCH_HEIGHT = 3,
};

void lab_nvn_texture_stage(void *staging, uint8_t *expected, size_t bytes);

/* Persistent two-layer fixture backing. The replay only updates layer 1. */
uint8_t *lab_nvn_replay_texture_create(const uint8_t *linear, size_t bytes);
typedef void (*LabNvnDirtyCallback)(void *context, const LabTextureRect *rect);

void lab_nvn_replay_texture_copy(uint8_t *storage, void *linear, size_t pitch,
    LabTextureRect rect, bool read, LabNvnDirtyCallback dirty, void *context);

// Verify a strided GPU render-target rectangle copied back into NVN storage.
void lab_nvn_verify_render_target_writeback(const uint8_t *pixels, size_t pitch,
    uint32_t width, uint32_t height);

// Replace the staging rows with bytes read back through the NVN frontend.
void lab_nvn_roundtrip_bc1_writeback(uint8_t *pixels, size_t pitch, LabTextureRect box,
    const uint8_t *encoded_reference);

// Three 9x5 layers with 64-byte rows and 256-byte layer stride.
void lab_nvn_layered_blocks(uint8_t *pixels, unsigned block_bytes);

#endif
