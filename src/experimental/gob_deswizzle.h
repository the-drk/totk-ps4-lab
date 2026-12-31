#ifndef LAB_GOB_DESWIZZLE_H
#define LAB_GOB_DESWIZZLE_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for a block-linear GOB layout and its strip-split deswizzle.
// Blocks are arranged in 64-byte-wide, 8-block-high GOB tiles. A strip is a
// vertical group of 8 << block_height_log2 block rows. This is a synthetic
// layout check based on the TOTKDroid test pattern, not the NVN layout, a
// texture loader or a console GPU path.
enum {
    LAB_GOB_MAX_LEVELS = 16,
    LAB_GOB_MAX_BLOCK_HEIGHT_LOG2 = 2,
    LAB_GOB_ALIGN = 512,
    LAB_GOB_MAX_BLOCK_BYTES = 32,
    LAB_GOB_GOB_BYTES = 512,
    LAB_GOB_GOB_ROW_BYTES = 64,
    LAB_GOB_GOB_ROWS = 8,
};

typedef enum {
    LAB_GOB_OK,
    LAB_GOB_INVALID,
} LabGobResult;

typedef struct {
    uint64_t offset;
    uint32_t wb, hb;
    uint32_t bh_log2;
    uint64_t bytes;
} LabGobLevel;

typedef struct {
    uint32_t levels;
    uint32_t bpb;
    LabGobLevel level[LAB_GOB_MAX_LEVELS];
    uint64_t layer_bytes;
} LabGobLayout;

// Build a mip chain for dimensions in blocks, bytes per block and a base
// block-height log2. Each level is aligned to LAB_GOB_ALIGN and has
// strips = ceil(hb / (8 << bh_log2)) and
// strip_bytes = ceil(wb * bpb / 64) * (512 << bh_log2).
LabGobResult lab_gob_layout(uint32_t wb, uint32_t hb, uint32_t bpb,
    uint32_t levels, uint32_t bh_log2, LabGobLayout *out);

// Deswizzle one level or one strip from block-linear GOB storage into linear
// rows with pitch wb * bpb. `src` starts at the level or strip boundary.
LabGobResult lab_gob_deswizzle(const uint8_t *src, uint8_t *dst, uint32_t wb,
    uint32_t rows, uint32_t bpb, uint32_t bh_log2);

#endif
