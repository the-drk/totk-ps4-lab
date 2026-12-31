#ifndef LAB_VULKAN_NVN_TEXTURE_H
#define LAB_VULKAN_NVN_TEXTURE_H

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

#endif
