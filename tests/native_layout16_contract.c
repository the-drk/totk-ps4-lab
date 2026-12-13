#include "native_layout16.h"
#include "native_vm16.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "layout line %d: %s\n", __LINE__, #x); abort(); } } while (0)
static unsigned random_state = 0x504c414e;
static unsigned random_next(void) {
    random_state ^= random_state << 13; random_state ^= random_state >> 17;
    random_state ^= random_state << 5; return random_state;
}
static void randomized_model(void) {
    // Independent 1 KiB occupancy oracle. Generated spans remain byte ranges;
    // page policy is inferred from per-cell ownership, not the planner loops.
    for (unsigned trial = 0; trial < 5000; ++trial) {
        LabNativeSegment16 spans[8];
        int cells[64], actual[4], expected[4];
        for (unsigned i = 0; i < 64; ++i) cells[i] = LAB_VM16_RESERVED;
        size_t count = random_next() % 9;
        int valid = 1;
        for (size_t i = 0; i < count; ++i) {
            size_t first = random_next() % 64, length = 1 + random_next() % (64 - first);
            int permission = (int)(random_next() % 3);
            spans[i] = (LabNativeSegment16){first * 1024, length * 1024, permission};
            for (size_t cell = first; cell < first + length; ++cell) {
                if (cells[cell] != LAB_VM16_RESERVED) valid = 0;
                cells[cell] = permission;
            }
        }
        for (unsigned page = 0; page < 4; ++page) {
            expected[page] = cells[page * 16];
            for (unsigned cell = page * 16; cell < (page + 1) * 16; ++cell)
                if (cells[cell] != expected[page]) valid = 0;
        }
        REQUIRE(lab_native_layout16(4 * LAB_VM16_PAGE, spans, count, actual, 4) == valid);
        if (valid) for (unsigned page = 0; page < 4; ++page) REQUIRE(actual[page] == expected[page]);
    }
}
int main(void) {
    const size_t page = LAB_VM16_PAGE;
    int permissions[4];
    LabNativeSegment16 segments[] = {
        {2 * page, page, LAB_VM16_RW}, {0, 4096, LAB_VM16_READ},
        {4096, page - 4096, LAB_VM16_READ}, {3 * page, page, LAB_VM16_NONE}
    };
    REQUIRE(lab_native_layout16(4 * page, segments, 4, permissions, 4));
    REQUIRE(permissions[0] == LAB_VM16_READ && permissions[1] == LAB_VM16_RESERVED
        && permissions[2] == LAB_VM16_RW && permissions[3] == LAB_VM16_NONE);
    segments[2].permission = LAB_VM16_RW; // Same native page, conflicting protection.
    REQUIRE(!lab_native_layout16(4 * page, segments, 4, permissions, 4));
    segments[2].permission = LAB_VM16_READ;
    segments[2].offset = 4095; // Overlap, independent of matching permissions.
    REQUIRE(!lab_native_layout16(4 * page, segments, 4, permissions, 4));
    segments[2].offset = 4097; --segments[2].bytes; // One-byte inaccessible hole.
    REQUIRE(!lab_native_layout16(4 * page, segments, 4, permissions, 4));
    segments[2].offset = 4096; ++segments[2].bytes;
    segments[0].bytes = SIZE_MAX;
    REQUIRE(!lab_native_layout16(4 * page, segments, 4, permissions, 4));
    segments[0].bytes = page;
    REQUIRE(!lab_native_layout16(4 * page, segments, 4, permissions, 3));
    REQUIRE(!lab_native_layout16(4 * page - 1, segments, 4, permissions, 4));
    REQUIRE(!lab_native_layout16(4 * page, NULL, 1, permissions, 4));
    REQUIRE(lab_native_layout16(4 * page, NULL, 0, permissions, 4));
    for (unsigned i = 0; i < 4; ++i) REQUIRE(permissions[i] == LAB_VM16_RESERVED);
    // Exhaust all permission assignments in four 4 KiB subunits. Only equal
    // assignments may form one native page; no union-of-permissions policy.
    for (unsigned pattern = 0; pattern < 81; ++pattern) {
        unsigned code = pattern;
        for (unsigned i = 0; i < 4; ++i) {
            segments[i] = (LabNativeSegment16){i * 4096, 4096, (int)(code % 3)};
            code /= 3;
        }
        int same = segments[0].permission == segments[1].permission
            && segments[0].permission == segments[2].permission
            && segments[0].permission == segments[3].permission;
        REQUIRE(lab_native_layout16(page, segments, 4, permissions, 1) == same);
        if (same) REQUIRE(permissions[0] == segments[0].permission);
    }
    randomized_model();
    puts("PASS native layout planner: unordered compatible spans, holes, conflicts, overlaps, overflow, exhaustive four-subunit permissions and 5000 independent occupancy-model cases; no mappings changed");
    return 0;
}
