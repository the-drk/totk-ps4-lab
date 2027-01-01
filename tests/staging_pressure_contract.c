#include "staging_pressure.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "staging pressure contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

enum {
    BLOCK = 16,
    HELD = 2,
    SPARE = 18,
    RESERVE_LAST = 2,
};

static int stage_at(LabStaging *state, uint64_t bytes, uint64_t alignment,
    uint64_t want_offset) {
    uint64_t offset = 99;
    if (lab_staging_stage(state, bytes, alignment, &offset) != LAB_STAGING_OK)
        return 0;
    return offset == want_offset;
}

static int try_at(LabStaging *state, uint64_t bytes, uint64_t alignment,
    uint64_t want_offset) {
    uint64_t offset = 99;
    if (lab_staging_try(state, bytes, alignment, &offset) != LAB_STAGING_OK)
        return 0;
    return offset == want_offset;
}

int main(void) {
    LabStaging state;
    uint64_t offset = 0, reclaimed = 0;
    unsigned rejected = 0;

    lab_staging_init(&state);
    CHECK(lab_staging_reserve(NULL, BLOCK, HELD, SPARE, RESERVE_LAST, 0)
        == LAB_STAGING_INVALID);
    CHECK(lab_staging_reserve(&state, 0, HELD, SPARE, RESERVE_LAST, 0)
        == LAB_STAGING_INVALID);
    CHECK(lab_staging_reserve(&state, BLOCK, 0, SPARE, RESERVE_LAST, 0)
        == LAB_STAGING_INVALID);
    CHECK(lab_staging_reserve(&state, BLOCK, HELD, 0, RESERVE_LAST, 0)
        == LAB_STAGING_INVALID);
    CHECK(lab_staging_reserve(&state, BLOCK, HELD, SPARE, 0, 0)
        == LAB_STAGING_INVALID);
    CHECK(lab_staging_reserve(&state, BLOCK, HELD, SPARE, SPARE, 0)
        == LAB_STAGING_INVALID);
    CHECK(lab_staging_reserve(&state, BLOCK, LAB_STAGING_MAX_BLOCKS, SPARE,
        RESERVE_LAST, 0) == LAB_STAGING_INVALID);
    CHECK(lab_staging_new_op(&state) == LAB_STAGING_INVALID);
    CHECK(lab_staging_stage(&state, 1, 1, &offset) == LAB_STAGING_INVALID);
    CHECK(lab_staging_trim(&state, &reclaimed) == LAB_STAGING_INVALID);
    rejected += 10;
    puts("PASS staging pressure initial state and reserve arguments");

    CHECK(lab_staging_reserve(&state, BLOCK, HELD, SPARE, RESERVE_LAST, BLOCK)
        == LAB_STAGING_OK);
    CHECK(state.reserved && state.block_count == HELD + 1
        && state.reserved_bytes == (uint64_t)HELD * BLOCK + SPARE);
    CHECK(state.spare_normal_limit == SPARE - RESERVE_LAST);
    CHECK(lab_staging_trim(&state, &reclaimed) == LAB_STAGING_OK
        && reclaimed == 0 && state.block_count == HELD + 1);
    puts("PASS staging pressure reserves held and spare blocks");

    // Fill the held blocks, then allocate one block from the device budget.
    CHECK(state.new_budget == BLOCK);
    CHECK(lab_staging_new_op(&state) == LAB_STAGING_OK);
    CHECK(lab_staging_new_op(&state) == LAB_STAGING_INVALID);
    rejected++;
    CHECK(stage_at(&state, 8, 1, 0));
    CHECK(stage_at(&state, 8, 1, 8));
    CHECK(stage_at(&state, 8, 1, 0));
    CHECK(stage_at(&state, 8, 1, 8));
    CHECK(!state.short_fallback && !state.spare_touched);
    CHECK(stage_at(&state, 8, 1, 0));
    CHECK(state.block_count == HELD + 2 && state.new_budget == 0
        && !state.short_fallback && !state.spare_touched);
    puts("PASS staging pressure uses held blocks then one budget block");

    // Optional work uses the spare block up to its normal limit, then fails.
    CHECK(lab_staging_try(&state, BLOCK, 1, &offset) == LAB_STAGING_OK);
    CHECK(lab_staging_try(&state, 9, 1, &offset) == LAB_STAGING_SHORT);
    CHECK(lab_staging_end_op(&state) == LAB_STAGING_OK);
    CHECK(lab_staging_end_op(&state) == LAB_STAGING_INVALID);
    rejected++;
    CHECK(lab_staging_trim(&state, &reclaimed) == LAB_STAGING_OK
        && reclaimed == BLOCK && state.block_count == HELD + 1);
    puts("PASS staging pressure trims the budget block when idle");

    // Repeated operations reuse held blocks and keep alignment.
    for (unsigned i = 0; i < 60; ++i) {
        CHECK(lab_staging_new_op(&state) == LAB_STAGING_OK);
        CHECK(stage_at(&state, 1, 1, 0));
        CHECK(stage_at(&state, 5, 4, 4));
        CHECK(stage_at(&state, 7, 1, 9));
        CHECK(lab_staging_end_op(&state) == LAB_STAGING_OK);
        if (i == 0)
            CHECK(lab_staging_trim(&state, &reclaimed) == LAB_STAGING_OK
                && reclaimed == 0 && state.block_count == HELD + 1);
    }
    puts("PASS staging pressure reuses held blocks across operations");

    // Argument checks inside an operation.
    CHECK(lab_staging_new_op(&state) == LAB_STAGING_OK);
    CHECK(lab_staging_stage(&state, 0, 1, &offset) == LAB_STAGING_INVALID);
    CHECK(lab_staging_stage(&state, 1, 0, &offset) == LAB_STAGING_INVALID);
    CHECK(lab_staging_stage(&state, 1, 3, &offset) == LAB_STAGING_INVALID);
    CHECK(lab_staging_stage(&state, 1, 1, NULL) == LAB_STAGING_INVALID);
    CHECK(lab_staging_try(&state, 0, 1, &offset) == LAB_STAGING_INVALID);
    CHECK(lab_staging_trim(&state, &reclaimed) == LAB_STAGING_INVALID);
    rejected += 6;
    CHECK(lab_staging_end_op(&state) == LAB_STAGING_OK);
    puts("PASS staging pressure rejects invalid requests");

    // Budget is gone. Required staging falls back to the spare block: normal
    // staging stops before the reserved tail, required staging may use it.
    CHECK(lab_staging_new_op(&state) == LAB_STAGING_OK);
    CHECK(stage_at(&state, BLOCK, 1, 0));
    CHECK(stage_at(&state, BLOCK, 1, 0));
    CHECK(!state.short_fallback && !state.spare_touched);
    CHECK(stage_at(&state, 6, 1, 0));
    CHECK(state.short_fallback && state.spare_touched);
    CHECK(stage_at(&state, 6, 1, 6));
    CHECK(try_at(&state, 4, 1, 12));
    CHECK(lab_staging_try(&state, 1, 1, &offset) == LAB_STAGING_SHORT);
    CHECK(stage_at(&state, 2, 1, 16));
    CHECK(lab_staging_try(&state, 1, 1, &offset) == LAB_STAGING_SHORT);
    CHECK(lab_staging_end_op(&state) == LAB_STAGING_OK);
    CHECK(state.short_allocs == 3);
    puts("PASS staging pressure spare block reserve tail and try limits");

    // A new operation resets the spare block front to back. A request larger
    // than the spare block fails for optional work.
    CHECK(lab_staging_new_op(&state) == LAB_STAGING_OK);
    CHECK(!state.short_fallback && !state.spare_touched);
    CHECK(stage_at(&state, BLOCK, 1, 0));
    CHECK(stage_at(&state, BLOCK, 1, 0));
    CHECK(stage_at(&state, 6, 1, 0));
    CHECK(lab_staging_try(&state, SPARE + 1, 1, &offset) == LAB_STAGING_SHORT);
    CHECK(state.short_allocs == 4);
    // When a budget block is available it is used before the spare block.
    CHECK(lab_staging_set_budget(&state, BLOCK) == LAB_STAGING_OK);
    CHECK(stage_at(&state, BLOCK, 1, 0));
    CHECK(state.block_count == HELD + 2 && state.new_budget == 0);
    CHECK(lab_staging_end_op(&state) == LAB_STAGING_OK);
    CHECK(lab_staging_trim(&state, &reclaimed) == LAB_STAGING_OK
        && reclaimed == BLOCK && state.block_count == HELD + 1);
    puts("PASS staging pressure spare reset and new block priority");

    CHECK(lab_staging_new_op(&state) == LAB_STAGING_OK);
    CHECK(!state.short_fallback && !state.spare_touched);
    CHECK(stage_at(&state, BLOCK, 1, 0));
    CHECK(stage_at(&state, BLOCK, 1, 0));
    CHECK(stage_at(&state, 1, 1, 0));
    CHECK(lab_staging_end_op(&state) == LAB_STAGING_OK);
    CHECK(lab_staging_trim(&state, &reclaimed) == LAB_STAGING_OK
        && reclaimed == 0 && state.reclaimed_bytes == 2 * BLOCK);
    printf("PASS staging pressure contract: ops=%u blocks=%u reclaimed=%llu "
        "short_allocs=%u rejected=%u\n",
        state.ops, state.block_count,
        (unsigned long long)state.reclaimed_bytes, state.short_allocs, rejected);
    return 0;
}
