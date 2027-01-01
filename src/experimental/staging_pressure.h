#ifndef LAB_STAGING_PRESSURE_H
#define LAB_STAGING_PRESSURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for a bounded staging allocator under a synthetic device
// budget, based on the reserve, spare-block and trim test pattern from the
// Mario Kart 8 Deluxe PS4 staging-pressure check (MIT). It is not a Vulkan
// allocator, a driver memory path or a PS4 staging implementation.
enum {
    LAB_STAGING_MAX_BLOCKS = 8,
};

typedef enum {
    LAB_STAGING_OK,
    LAB_STAGING_INVALID,
    LAB_STAGING_SHORT,
} LabStagingResult;

typedef struct {
    uint64_t capacity;
    uint64_t used;
    bool active;
    bool held;
    bool spare;
} LabStagingBlock;

typedef struct {
    bool reserved;
    bool in_op;
    bool short_fallback;
    bool spare_touched;
    uint64_t block_bytes;
    uint64_t spare_bytes;
    uint64_t spare_normal_limit;
    uint64_t new_budget;
    unsigned held_blocks;
    unsigned block_count;
    LabStagingBlock blocks[LAB_STAGING_MAX_BLOCKS];
    unsigned ops;
    unsigned short_allocs;
    uint64_t reserved_bytes;
    uint64_t staged_bytes;
    uint64_t reclaimed_bytes;
} LabStaging;

void lab_staging_init(LabStaging *state);

// Reserve held blocks and one spare block up front. new_budget is the bytes
// available for additional staging blocks beyond the held and spare blocks.
// The spare block keeps reserve_last bytes for required staging only.
LabStagingResult lab_staging_reserve(LabStaging *state, uint64_t block_bytes,
    unsigned held_blocks, uint64_t spare_bytes, uint64_t reserve_last,
    uint64_t new_budget);

// Set the remaining budget for additional staging blocks.
LabStagingResult lab_staging_set_budget(LabStaging *state, uint64_t new_budget);

// Start one staging operation. Offsets reset on every active block, and the
// spare fallback markers clear. A second start before end fails.
LabStagingResult lab_staging_new_op(LabStaging *state);

// End the current staging operation. Required before trim.
LabStagingResult lab_staging_end_op(LabStaging *state);

// Required staging: use a held block, allocate a new block when budget allows,
// then fall back to the spare block including its reserved tail. Returns
// LAB_STAGING_SHORT when no block can hold the aligned request.
LabStagingResult lab_staging_stage(LabStaging *state, uint64_t bytes,
    uint64_t alignment, uint64_t *offset);

// Optional staging: use an existing block or the spare block without its
// reserved tail. Never allocates a new block. Returns LAB_STAGING_SHORT when
// the caller must leave the optional work out.
LabStagingResult lab_staging_try(LabStaging *state, uint64_t bytes,
    uint64_t alignment, uint64_t *offset);

// Free all non-held staging blocks and reset offsets while idle. Returns the
// reclaimed bytes in reclaimed_bytes and the added amount as the result.
LabStagingResult lab_staging_trim(LabStaging *state, uint64_t *reclaimed);

#endif
