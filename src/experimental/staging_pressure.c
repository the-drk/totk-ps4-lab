#include "staging_pressure.h"

#include <string.h>

static bool power_of_two(uint64_t value) {
    return value != 0 && (value & (value - 1)) == 0;
}

static bool align_up(uint64_t used, uint64_t alignment, uint64_t *aligned) {
    uint64_t mask = alignment - 1;
    if (used > UINT64_MAX - mask) return false;
    *aligned = (used + mask) & ~mask;
    return true;
}

static bool place(LabStagingBlock *block, uint64_t limit, uint64_t bytes,
    uint64_t alignment, uint64_t *offset) {
    uint64_t aligned = 0;
    if (!align_up(block->used, alignment, &aligned)) return false;
    if (aligned > limit || bytes > limit - aligned) return false;
    block->used = aligned + bytes;
    if (offset) *offset = aligned;
    return true;
}

void lab_staging_init(LabStaging *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
}

LabStagingResult lab_staging_reserve(LabStaging *state, uint64_t block_bytes,
    unsigned held_blocks, uint64_t spare_bytes, uint64_t reserve_last,
    uint64_t new_budget) {
    if (!state) return LAB_STAGING_INVALID;
    memset(state, 0, sizeof(*state));
    if (block_bytes == 0 || held_blocks == 0
        || held_blocks + 2 > LAB_STAGING_MAX_BLOCKS
        || spare_bytes == 0 || reserve_last == 0 || reserve_last >= spare_bytes)
        return LAB_STAGING_INVALID;
    state->block_bytes = block_bytes;
    state->spare_bytes = spare_bytes;
    state->spare_normal_limit = spare_bytes - reserve_last;
    state->new_budget = new_budget;
    state->held_blocks = held_blocks;
    for (unsigned i = 0; i < held_blocks; ++i) {
        state->blocks[i].active = true;
        state->blocks[i].held = true;
        state->blocks[i].capacity = block_bytes;
    }
    LabStagingBlock *spare = &state->blocks[held_blocks];
    spare->active = true;
    spare->spare = true;
    spare->capacity = spare_bytes;
    state->block_count = held_blocks + 1;
    state->reserved_bytes = (uint64_t)held_blocks * block_bytes + spare_bytes;
    state->reserved = true;
    return LAB_STAGING_OK;
}

LabStagingResult lab_staging_set_budget(LabStaging *state, uint64_t new_budget) {
    if (!state || !state->reserved) return LAB_STAGING_INVALID;
    state->new_budget = new_budget;
    return LAB_STAGING_OK;
}

LabStagingResult lab_staging_new_op(LabStaging *state) {
    if (!state || !state->reserved || state->in_op)
        return LAB_STAGING_INVALID;
    for (unsigned i = 0; i < state->block_count; ++i)
        if (state->blocks[i].active) state->blocks[i].used = 0;
    state->in_op = true;
    state->short_fallback = false;
    state->spare_touched = false;
    ++state->ops;
    return LAB_STAGING_OK;
}

LabStagingResult lab_staging_end_op(LabStaging *state) {
    if (!state || !state->in_op) return LAB_STAGING_INVALID;
    state->in_op = false;
    return LAB_STAGING_OK;
}

static int find_fit(const LabStaging *state, uint64_t bytes, uint64_t alignment,
    uint64_t spare_limit, bool include_spare, bool *used_spare,
    uint64_t *offset) {
    for (unsigned i = 0; i < state->block_count; ++i) {
        const LabStagingBlock *block = &state->blocks[i];
        if (!block->active || block->spare) continue;
        LabStagingBlock candidate = *block;
        if (place(&candidate, block->capacity, bytes, alignment, offset)) {
            *used_spare = false;
            return (int)i;
        }
    }
    if (include_spare) {
        for (unsigned i = 0; i < state->block_count; ++i) {
            const LabStagingBlock *block = &state->blocks[i];
            if (!block->active || !block->spare) continue;
            LabStagingBlock candidate = *block;
            if (place(&candidate, spare_limit, bytes, alignment, offset)) {
                *used_spare = true;
                return (int)i;
            }
        }
    }
    return -1;
}

static bool valid_request(const LabStaging *state, uint64_t bytes,
    uint64_t alignment, const uint64_t *offset) {
    return state && state->reserved && state->in_op && offset && bytes > 0
        && power_of_two(alignment);
}

LabStagingResult lab_staging_try(LabStaging *state, uint64_t bytes,
    uint64_t alignment, uint64_t *offset) {
    if (!valid_request(state, bytes, alignment, offset))
        return LAB_STAGING_INVALID;
    uint64_t placed = 0;
    bool used_spare = false;
    int index = find_fit(state, bytes, alignment, state->spare_normal_limit,
        true, &used_spare, &placed);
    if (index < 0) {
        ++state->short_allocs;
        return LAB_STAGING_SHORT;
    }
    LabStagingBlock *block = &state->blocks[index];
    if (!place(block, used_spare ? state->spare_normal_limit : block->capacity,
        bytes, alignment, NULL))
        return LAB_STAGING_INVALID;
    if (used_spare) state->spare_touched = true;
    state->staged_bytes += bytes;
    *offset = placed;
    return LAB_STAGING_OK;
}

LabStagingResult lab_staging_stage(LabStaging *state, uint64_t bytes,
    uint64_t alignment, uint64_t *offset) {
    if (!valid_request(state, bytes, alignment, offset))
        return LAB_STAGING_INVALID;
    uint64_t placed = 0;
    bool used_spare = false;
    int index = find_fit(state, bytes, alignment, state->spare_bytes, false,
        &used_spare, &placed);
    if (index < 0 && state->new_budget >= state->block_bytes
        && bytes <= state->block_bytes && state->block_count < LAB_STAGING_MAX_BLOCKS) {
        LabStagingBlock *block = &state->blocks[state->block_count];
        *block = (LabStagingBlock){state->block_bytes, 0, true, false, false};
        if (place(block, block->capacity, bytes, alignment, &placed)) {
            ++state->block_count;
            state->new_budget -= state->block_bytes;
            state->staged_bytes += bytes;
            *offset = placed;
            return LAB_STAGING_OK;
        }
    }
    if (index < 0) {
        index = find_fit(state, bytes, alignment, state->spare_bytes, true,
            &used_spare, &placed);
        if (index >= 0) state->short_fallback = true;
    }
    if (index < 0) {
        ++state->short_allocs;
        return LAB_STAGING_SHORT;
    }
    LabStagingBlock *block = &state->blocks[index];
    if (!place(block, used_spare ? state->spare_bytes : block->capacity,
        bytes, alignment, NULL))
        return LAB_STAGING_INVALID;
    if (used_spare) state->spare_touched = true;
    state->staged_bytes += bytes;
    *offset = placed;
    return LAB_STAGING_OK;
}

LabStagingResult lab_staging_trim(LabStaging *state, uint64_t *reclaimed) {
    if (reclaimed) *reclaimed = 0;
    if (!state || !state->reserved || state->in_op || !reclaimed)
        return LAB_STAGING_INVALID;
    uint64_t total = 0;
    unsigned write = 0;
    for (unsigned i = 0; i < state->block_count; ++i) {
        LabStagingBlock block = state->blocks[i];
        if (!block.active || block.held || block.spare) {
            state->blocks[write++] = block;
            continue;
        }
        total += block.capacity;
    }
    for (unsigned i = write; i < state->block_count; ++i)
        state->blocks[i] = (LabStagingBlock){0};
    state->block_count = write;
    for (unsigned i = 0; i < state->block_count; ++i) {
        if (state->blocks[i].active) state->blocks[i].used = 0;
    }
    state->spare_touched = false;
    state->reclaimed_bytes += total;
    *reclaimed = total;
    return LAB_STAGING_OK;
}
