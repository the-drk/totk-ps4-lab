#ifndef LAB_COMPRESSED_TARGET_H
#define LAB_COMPRESSED_TARGET_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for compressed render-target block tracking and tile-ordered
// resolve. Pixels are grouped into 4x4 blocks of 8 bytes. Blocks are stored in
// 4x4 block tiles, with tiles in row-major order. Width and height must be
// multiples of 16 so every tile is full. This is not the NVN layout, a BC1
// encoder, a renderer integration or a console GPU path.
enum {
    LAB_TARGET_MAX_DIM = 64,
    LAB_TARGET_TILE_PIXELS = 16,
    LAB_TARGET_BLOCK_PIXELS = 4,
    LAB_TARGET_BLOCK_BYTES = 8,
    LAB_TARGET_MAX_BLOCKS = 256,
    LAB_TARGET_MAX_RANGES = 128,
};

typedef enum {
    LAB_TARGET_OK,
    LAB_TARGET_INVALID,
    LAB_TARGET_BUSY,
    LAB_TARGET_FULL,
    LAB_TARGET_NOT_READY,
} LabTargetResult;

typedef struct {
    uint32_t offset;
    uint32_t length;
} LabTargetRange;

typedef struct {
    bool initialized;
    bool resident;
    bool in_flight;
    uint32_t width, height, blocks_x, blocks_y;
    uint64_t dirty[LAB_TARGET_MAX_BLOCKS / 64];
    uint32_t dirty_blocks;
    uint64_t resolves;
} LabTarget;

// Initialize a target. A new target has every block dirty and is not resident.
LabTargetResult lab_target_init(LabTarget *target, uint32_t width, uint32_t height);

// Mark every block touched by the pixel rectangle as dirty. Partial blocks are
// marked as whole blocks. Overlapping writes do not increase the dirty count.
// Writes during GPU use stay dirty for the next resolve.
LabTargetResult lab_target_write(LabTarget *target,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height);

// A clean resident target may enter GPU use. A second use or an in-flight
// resolve fails.
LabTargetResult lab_target_begin_use(LabTarget *target);
LabTargetResult lab_target_end_use(LabTarget *target);

// Emit contiguous dirty runs in tile storage order and clear the dirty set.
// A clean target returns count 0. A capacity smaller than the required range
// count fails with FULL and leaves the dirty set unchanged. Resolving while a
// GPU use is in flight fails with BUSY.
LabTargetResult lab_target_resolve(LabTarget *target,
    LabTargetRange *ranges, uint32_t capacity, uint32_t *count);

#endif
