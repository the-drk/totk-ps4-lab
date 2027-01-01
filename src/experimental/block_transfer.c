#include "block_transfer.h"

bool lab_block_transfer(LabBlockTransfer *out, uint32_t width, uint32_t height,
    uint32_t layers, unsigned block_bytes, int64_t row, int64_t layer, uint64_t budget) {
    if (!out) return false;
    *out = (LabBlockTransfer){0};
    if (!width || !height || !layers || (block_bytes != 8 && block_bytes != 16) ||
        row < 0 || layer < 0) return false;
    const uint64_t payload = ((width + UINT64_C(3)) / 4) * block_bytes;
    const uint64_t rows = (height + UINT64_C(3)) / 4;
    const uint64_t pitch = row ? (uint64_t)row : payload;
    // bufferRowLength and bufferImageHeight are whole blocks in texel units.
    // Vulkan also limits a buffer-to-image row to 2^31 - 1 bytes.
    if (pitch < payload || pitch % block_bytes || pitch > INT32_MAX) return false;
    const uint64_t stride = layer ? (uint64_t)layer : pitch * rows;
    if (stride < pitch * rows || stride % pitch || stride / pitch > UINT32_MAX / 4 ||
        stride > budget / layers) return false;
    *out = (LabBlockTransfer){
        .row = pitch, .layer = stride, .allocation = stride * layers,
        .span = stride * (layers - 1) + pitch * (rows - 1) + payload,
        .row_texels = (uint32_t)(pitch / block_bytes * 4),
        .layer_rows = (uint32_t)(stride / pitch * 4),
    };
    return true;
}
