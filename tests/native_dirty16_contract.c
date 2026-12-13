#include "native_dirty16.h"
#include "native_vm16.h"
#include <stdio.h>
#include <stdlib.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "dirty expansion line %d: %s\n", __LINE__, #x); abort(); } } while (0)
static unsigned seed = 0x44495254;
static unsigned random_next(void) {
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed;
}
int main(void) {
    uintptr_t native[] = {0x4000, 0x8000, 0x10000}, logical[64];
    REQUIRE(lab_native_dirty16_expand(native, 3, 0, 0x18000, logical, 64) == 12);
    REQUIRE(logical[0] == 0x4000 && logical[7] == 0xb000 && logical[8] == 0x10000);
    REQUIRE(lab_native_dirty16_expand(native, 3, 0x7fff, 2, logical, 64) == 2);
    REQUIRE(logical[0] == 0x7000 && logical[1] == 0x8000);
    REQUIRE(lab_native_dirty16_expand(native, 3, 0, 0x18000, NULL, 0) == 12);
    logical[2] = UINTPTR_MAX;
    REQUIRE(lab_native_dirty16_expand(native, 3, 0, 0x18000, logical, 2) == 12);
    REQUIRE(logical[2] == UINTPTR_MAX);
    REQUIRE(lab_native_dirty16_expand(NULL, 0, 0, 1, NULL, 0) == 0);
    REQUIRE(lab_native_dirty16_expand(native, 3, UINTPTR_MAX, 1, logical, 64) == UINT64_MAX);
    native[1] = native[0];
    logical[0] = UINTPTR_MAX;
    REQUIRE(lab_native_dirty16_expand(native, 3, 0, 0x18000, logical, 64) == UINT64_MAX);
    REQUIRE(logical[0] == UINTPTR_MAX);
    native[1] = 0x8001;
    REQUIRE(lab_native_dirty16_expand(native, 3, 0, 0x18000, logical, 64) == UINT64_MAX);
    // Independent per-logical-unit oracle, random native bitmap/query/capacity.
    for (unsigned trial = 0; trial < 5000; ++trial) {
        uintptr_t source[16], expected[64];
        unsigned bitmap = random_next() & 0xffff;
        size_t count = 0, required = 0;
        for (unsigned i = 0; i < 16; ++i) if (bitmap & (1u << i)) source[count++] = i * LAB_VM16_PAGE;
        uintptr_t query = random_next() % (16 * LAB_VM16_PAGE);
        size_t bytes = 1 + random_next() % (16 * LAB_VM16_PAGE - query);
        size_t capacity = random_next() % 65;
        for (unsigned i = 0; i < 64; ++i) {
            uintptr_t low = i * 4096, high = low + 4096;
            if ((bitmap & (1u << (i / 4))) && low < query + bytes && high > query)
                expected[required++] = low;
            logical[i] = UINTPTR_MAX;
        }
        REQUIRE(lab_native_dirty16_expand(source, count, query, bytes, logical, capacity) == required);
        for (size_t i = 0; i < 64; ++i)
            REQUIRE(logical[i] == (i < capacity && i < required ? expected[i] : UINTPTR_MAX));
    }
    puts("PASS coarse native dirty expansion: sorted conservative logical invalidations, byte boundaries, required-capacity reporting, malformed input refusal and 5000 independent model cases");
    return 0;
}
