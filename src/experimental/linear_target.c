#include "linear_target.h"

#include <stddef.h>
#include <string.h>

uint64_t lab_linear_pitch(uint64_t row_bytes, uint64_t alignment) {
    if (row_bytes == 0) return 0;
    if (alignment == 0) return row_bytes;
    if (row_bytes > UINT64_MAX - (alignment - 1)) return 0;
    return (row_bytes + alignment - 1) / alignment * alignment;
}

LabLinearResult lab_linear_source_stride(const LabLinearTexture *texture,
    uint64_t row_bytes, uint32_t height, uint64_t alignment,
    uint64_t *stride, uint64_t *total) {
    if (stride) *stride = 0;
    if (total) *total = 0;
    if (!texture || !stride || !total || row_bytes == 0 || height == 0
        || height > LAB_LINEAR_MAX_HEIGHT)
        return LAB_LINEAR_INVALID;
    uint64_t result;
    if (texture->flags & LAB_LINEAR_FLAG_RENDER_TARGET)
        result = lab_linear_pitch(row_bytes, alignment);
    else if (texture->flags & LAB_LINEAR_FLAG_EXPLICIT_STRIDE)
        result = texture->builder_stride;
    else
        result = lab_linear_pitch(row_bytes, alignment);
    if (result == 0 || result < row_bytes
        || result > UINT64_MAX / height)
        return LAB_LINEAR_INVALID;
    *stride = result;
    *total = result * height;
    return LAB_LINEAR_OK;
}

LabLinearResult lab_linear_upload(uint8_t *dst, uint64_t row_bytes,
    uint32_t height, const uint8_t *src, uint64_t src_bytes,
    const LabLinearTexture *texture, uint64_t alignment) {
    if (!dst || !src) return LAB_LINEAR_INVALID;
    uint64_t stride = 0, total = 0;
    LabLinearResult result = lab_linear_source_stride(texture, row_bytes, height,
        alignment, &stride, &total);
    if (result != LAB_LINEAR_OK) return result;
    if (src_bytes < total) return LAB_LINEAR_SHORT;
    for (uint32_t y = 0; y < height; y++) {
        memcpy(dst + (size_t)y * (size_t)row_bytes,
            src + (size_t)y * (size_t)stride, (size_t)row_bytes);
    }
    return LAB_LINEAR_OK;
}
