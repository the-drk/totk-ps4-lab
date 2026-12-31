#include "compressed_target.h"

#include <stddef.h>
#include <string.h>

static bool block_dirty(const LabTarget *target, uint32_t index) {
    return (target->dirty[index / 64] & (1ull << (index % 64))) != 0;
}

static void mark_block_dirty(LabTarget *target, uint32_t index) {
    uint64_t bit = 1ull << (index % 64);
    if (target->dirty[index / 64] & bit) return;
    target->dirty[index / 64] |= bit;
    target->dirty_blocks++;
}

static bool ready_valid(const LabTarget *target) {
    return target && target->initialized;
}

LabTargetResult lab_target_init(LabTarget *target, uint32_t width, uint32_t height) {
    if (!target || width == 0 || height == 0
        || width > LAB_TARGET_MAX_DIM || height > LAB_TARGET_MAX_DIM
        || width % LAB_TARGET_TILE_PIXELS != 0
        || height % LAB_TARGET_TILE_PIXELS != 0)
        return LAB_TARGET_INVALID;
    memset(target, 0, sizeof(*target));
    target->initialized = true;
    target->width = width;
    target->height = height;
    target->blocks_x = width / LAB_TARGET_BLOCK_PIXELS;
    target->blocks_y = height / LAB_TARGET_BLOCK_PIXELS;
    for (uint32_t index = 0; index < target->blocks_x * target->blocks_y; index++)
        mark_block_dirty(target, index);
    return LAB_TARGET_OK;
}

static uint32_t storage_index(const LabTarget *target, uint32_t bx, uint32_t by) {
    uint32_t tiles_x = target->blocks_x / 4;
    uint32_t tile_x = bx / 4;
    uint32_t tile_y = by / 4;
    uint32_t local = (by % 4) * 4 + (bx % 4);
    return (tile_y * tiles_x + tile_x) * 16 + local;
}

LabTargetResult lab_target_write(LabTarget *target,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    if (!ready_valid(target) || width == 0 || height == 0)
        return LAB_TARGET_INVALID;
    if (x > target->width || y > target->height
        || width > target->width - x || height > target->height - y)
        return LAB_TARGET_INVALID;
    uint32_t first_x = x / LAB_TARGET_BLOCK_PIXELS;
    uint32_t first_y = y / LAB_TARGET_BLOCK_PIXELS;
    uint32_t last_x = (x + width - 1) / LAB_TARGET_BLOCK_PIXELS;
    uint32_t last_y = (y + height - 1) / LAB_TARGET_BLOCK_PIXELS;
    for (uint32_t by = first_y; by <= last_y; by++) {
        for (uint32_t bx = first_x; bx <= last_x; bx++)
            mark_block_dirty(target, storage_index(target, bx, by));
    }
    return LAB_TARGET_OK;
}

LabTargetResult lab_target_begin_use(LabTarget *target) {
    if (!ready_valid(target)) return LAB_TARGET_INVALID;
    if (target->in_flight) return LAB_TARGET_BUSY;
    if (!target->resident || target->dirty_blocks != 0) return LAB_TARGET_NOT_READY;
    target->in_flight = true;
    return LAB_TARGET_OK;
}

LabTargetResult lab_target_end_use(LabTarget *target) {
    if (!ready_valid(target)) return LAB_TARGET_INVALID;
    if (!target->in_flight) return LAB_TARGET_INVALID;
    target->in_flight = false;
    return LAB_TARGET_OK;
}

LabTargetResult lab_target_resolve(LabTarget *target,
    LabTargetRange *ranges, uint32_t capacity, uint32_t *count) {
    if (!count) return LAB_TARGET_INVALID;
    *count = 0;
    if (!ready_valid(target) || !ranges || capacity == 0) return LAB_TARGET_INVALID;
    if (target->in_flight) return LAB_TARGET_BUSY;
    if (target->dirty_blocks == 0) {
        target->resident = true;
        target->resolves++;
        return LAB_TARGET_OK;
    }
    LabTargetRange needed[LAB_TARGET_MAX_RANGES];
    uint32_t needed_count = 0;
    uint32_t total = target->blocks_x * target->blocks_y;
    bool open = false;
    uint32_t start = 0, length = 0;
    for (uint32_t index = 0; index <= total; index++) {
        bool dirty = index < total && block_dirty(target, index);
        if (dirty) {
            if (!open) {
                open = true;
                start = index;
                length = 1;
            } else {
                length++;
            }
        } else if (open) {
            if (needed_count >= LAB_TARGET_MAX_RANGES) return LAB_TARGET_FULL;
            needed[needed_count].offset = start * LAB_TARGET_BLOCK_BYTES;
            needed[needed_count].length = length * LAB_TARGET_BLOCK_BYTES;
            needed_count++;
            open = false;
        }
    }
    if (needed_count > capacity) return LAB_TARGET_FULL;
    for (uint32_t index = 0; index < needed_count; index++)
        ranges[index] = needed[index];
    memset(target->dirty, 0, sizeof(target->dirty));
    target->dirty_blocks = 0;
    target->resident = true;
    target->resolves++;
    *count = needed_count;
    return LAB_TARGET_OK;
}
