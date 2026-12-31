#include "compressed_target.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "compressed target contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabTarget target;
    LabTargetRange ranges[LAB_TARGET_MAX_RANGES];
    uint32_t count = 99;
    unsigned rejected = 0, full = 0, busy = 0;

    CHECK(lab_target_init(NULL, 16, 16) == LAB_TARGET_INVALID);
    CHECK(lab_target_init(&target, 0, 16) == LAB_TARGET_INVALID);
    CHECK(lab_target_init(&target, 16, 0) == LAB_TARGET_INVALID);
    CHECK(lab_target_init(&target, 12, 16) == LAB_TARGET_INVALID);
    CHECK(lab_target_init(&target, 16, 16 + 8) == LAB_TARGET_INVALID);
    CHECK(lab_target_init(&target, 80, 16) == LAB_TARGET_INVALID);
    rejected += 6;
    CHECK(lab_target_init(&target, 64, 64) == LAB_TARGET_OK);
    CHECK(target.blocks_x == 16 && target.blocks_y == 16 && target.dirty_blocks == 256
        && !target.resident && !target.in_flight);
    CHECK(lab_target_begin_use(&target) == LAB_TARGET_NOT_READY);
    puts("PASS compressed target initialization and readiness");

    CHECK(lab_target_resolve(&target, NULL, 1, &count) == LAB_TARGET_INVALID && count == 0);
    CHECK(lab_target_resolve(&target, ranges, 0, &count) == LAB_TARGET_INVALID && count == 0);
    CHECK(lab_target_resolve(&target, ranges, 1, NULL) == LAB_TARGET_INVALID);
    rejected += 3;
    CHECK(lab_target_resolve(&target, ranges, 1, &count) == LAB_TARGET_OK && count == 1);
    CHECK(ranges[0].offset == 0 && ranges[0].length == 256 * 8);
    CHECK(target.dirty_blocks == 0 && target.resident && target.resolves == 1);
    CHECK(lab_target_resolve(&target, ranges, 1, &count) == LAB_TARGET_OK && count == 0
        && target.resolves == 2);
    puts("PASS compressed target full resolve and clean reuse");

    CHECK(lab_target_begin_use(&target) == LAB_TARGET_OK);
    CHECK(target.in_flight);
    CHECK(lab_target_begin_use(&target) == LAB_TARGET_BUSY);
    busy++;
    CHECK(lab_target_end_use(&target) == LAB_TARGET_OK);
    CHECK(lab_target_end_use(&target) == LAB_TARGET_INVALID);
    rejected++;
    CHECK(lab_target_begin_use(&target) == LAB_TARGET_OK);
    CHECK(lab_target_write(&target, 5, 7, 4, 4) == LAB_TARGET_OK);
    CHECK(target.dirty_blocks == 4);
    CHECK(lab_target_resolve(&target, ranges, 4, &count) == LAB_TARGET_BUSY && count == 0);
    busy++;
    CHECK(lab_target_end_use(&target) == LAB_TARGET_OK);
    CHECK(lab_target_begin_use(&target) == LAB_TARGET_NOT_READY);
    CHECK(lab_target_resolve(&target, ranges, 1, &count) == LAB_TARGET_FULL && count == 0);
    CHECK(target.dirty_blocks == 4);
    full++;
    CHECK(lab_target_resolve(&target, ranges, 2, &count) == LAB_TARGET_OK && count == 2);
    CHECK(ranges[0].offset == 5 * 8 && ranges[0].length == 2 * 8);
    CHECK(ranges[1].offset == 9 * 8 && ranges[1].length == 2 * 8);
    CHECK(target.dirty_blocks == 0);
    puts("PASS compressed target partial block tracking and flight gating");

    CHECK(lab_target_write(&target, 15, 0, 2, 4) == LAB_TARGET_OK);
    CHECK(target.dirty_blocks == 2);
    CHECK(lab_target_resolve(&target, ranges, 2, &count) == LAB_TARGET_OK && count == 2);
    CHECK(ranges[0].offset == 3 * 8 && ranges[0].length == 8);
    CHECK(ranges[1].offset == 16 * 8 && ranges[1].length == 8);
    CHECK(lab_target_write(&target, 0, 0, 4, 4) == LAB_TARGET_OK);
    CHECK(lab_target_write(&target, 1, 1, 2, 2) == LAB_TARGET_OK);
    CHECK(target.dirty_blocks == 1);
    CHECK(lab_target_write(&target, 60, 60, 4, 4) == LAB_TARGET_OK);
    CHECK(target.dirty_blocks == 2);
    puts("PASS compressed target tile ordering and overlap deduplication");

    CHECK(lab_target_write(NULL, 0, 0, 4, 4) == LAB_TARGET_INVALID);
    CHECK(lab_target_write(&target, 0, 0, 0, 4) == LAB_TARGET_INVALID);
    CHECK(lab_target_write(&target, 0, 0, 4, 0) == LAB_TARGET_INVALID);
    CHECK(lab_target_write(&target, 60, 0, 8, 4) == LAB_TARGET_INVALID);
    CHECK(lab_target_write(&target, 0, 60, 4, 8) == LAB_TARGET_INVALID);
    CHECK(lab_target_write(&target, 0xffffffffu, 0, 4, 4) == LAB_TARGET_INVALID);
    rejected += 6;
    CHECK(lab_target_begin_use(&target) == LAB_TARGET_NOT_READY);
    puts("PASS compressed target bounds validation");

    printf("PASS compressed target contract: blocks=256 dirty=2 full=%u busy=%u rejected=%u\n",
        full, busy, rejected);
    return 0;
}
