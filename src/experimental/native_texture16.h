#ifndef LAB_NATIVE_TEXTURE16_H
#define LAB_NATIVE_TEXTURE16_H
#include "texture_cache.h"
#include <stddef.h>

// A dedicated cache of linear RGBA8 images keyed by their host addresses.
// All entries use this format tag and pitch (zero selects tight packing).
// Serialize the cache across invalidation, upload planning and submission.
typedef struct {
    LabTextureCache *cache;
    uint32_t format, pitch;
} LabLinearTextures;

// lab_native_invalidate16 callback. Mark every overlapping alias, including
// busy images. An invalid binding rejects the entire batch without mutation.
int lab_linear_textures_invalidate(void *context, const uintptr_t *pages, size_t count);
#endif
