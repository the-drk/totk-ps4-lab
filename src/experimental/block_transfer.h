#ifndef LAB_BLOCK_TRANSFER_H
#define LAB_BLOCK_TRANSFER_H
#include <stdbool.h>
#include <stdint.h>

// Vulkan-compatible 4x4 block array. Strides are bytes, zero selects tight.
// span ends after the last payload byte. allocation includes trailing padding.
typedef struct {
    uint64_t row, layer, span, allocation;
    uint32_t row_texels, layer_rows;
} LabBlockTransfer;

bool lab_block_transfer(LabBlockTransfer *out, uint32_t width, uint32_t height,
    uint32_t layers, unsigned block_bytes, int64_t row, int64_t layer, uint64_t budget);
#endif
