#ifndef LAB_LINEAR_TARGET_H
#define LAB_LINEAR_TARGET_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for linear texture and render-target row strides. A linear
// render target ignores the builder's stride value and uses the device row
// alignment. An ordinary linear texture keeps an explicit builder stride when
// its flag requests one. This is a synthetic copy model, not the NVN upload
// path or a console driver path.
enum {
    LAB_LINEAR_FLAG_EXPLICIT_STRIDE = 0x10,
    LAB_LINEAR_FLAG_RENDER_TARGET = 0x40,
    LAB_LINEAR_MAX_HEIGHT = 4096,
};

typedef enum {
    LAB_LINEAR_OK,
    LAB_LINEAR_INVALID,
    LAB_LINEAR_SHORT,
} LabLinearResult;

typedef struct {
    uint32_t flags;
    uint64_t builder_stride;
} LabLinearTexture;

// Row pitch from device row alignment. Alignment 0 keeps packed rows.
uint64_t lab_linear_pitch(uint64_t row_bytes, uint64_t alignment);

// Compute the source row stride and total source bytes for height rows.
// Render-target flag wins over an explicit-stride flag and ignores
// builder_stride. Explicit stride without render-target flag uses
// builder_stride. Other linear textures use the aligned pitch.
LabLinearResult lab_linear_source_stride(const LabLinearTexture *texture,
    uint64_t row_bytes, uint32_t height, uint64_t alignment,
    uint64_t *stride, uint64_t *total);

// Copy height rows from src with the computed source stride into packed dst
// rows of row_bytes. src_bytes is the callers source buffer size.
LabLinearResult lab_linear_upload(uint8_t *dst, uint64_t row_bytes,
    uint32_t height, const uint8_t *src, uint64_t src_bytes,
    const LabLinearTexture *texture, uint64_t alignment);

#endif
