// Contract tests for the virtual-memory adapter (src/platform/mem_posix.c), granule from the build.
#include "platform.h"
#include <stdio.h>
#include <string.h>

#ifndef TOTK_LAB_MEM_GRANULE
#define TOTK_LAB_MEM_GRANULE 4096u
#endif
#define G ((uint64_t)TOTK_LAB_MEM_GRANULE)
static int failures;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void) {
    const uint64_t base = UINT64_C(0x60000000);   // fixed, below 2^39 and outside the ASan shadow gap
    uint64_t end = 0;
    CHECK(plat_mem_state(base, base + G, &end) == PLAT_MEM_FREE);
    CHECK(plat_mem_reserve(base, 16 * G, 0));
    CHECK(!plat_mem_reserve(base, G, 0));                 // taken
    CHECK(!plat_mem_reserve(base + 8 * G, 32 * G, 0));    // overlaps
    CHECK(!plat_mem_reserve(base + 64 * G + 1, G, 0));    // unaligned
    CHECK(!plat_mem_reserve(UINT64_C(1) << 39, G, 0));    // not below 2^39
    CHECK(plat_mem_state(base, base + 16 * G, &end) == PLAT_MEM_RESERVED && end == base + 16 * G);
    CHECK(!plat_mem_readable(base, 1));                   // inaccessible until committed
    CHECK(!plat_mem_protect(base, G, PLAT_PROT_READ));    // committed pages only

    CHECK(plat_mem_commit(base + 2 * G, 4 * G));
    CHECK(!plat_mem_commit(base + 14 * G, 4 * G));        // runs past the reservation
    CHECK(plat_mem_state(base + 2 * G, base + 16 * G, &end) == PLAT_PROT_RW && end == base + 6 * G);
    unsigned char *p = (unsigned char *)(uintptr_t)(base + 2 * G);
    memset(p, 0xab, 4 * G);
    CHECK(plat_mem_readable(base + 2 * G, 4 * G));
    CHECK(!plat_mem_readable(base + 2 * G, 5 * G));       // one page too many

    CHECK(plat_mem_protect(base + 3 * G, G, PLAT_PROT_READ));
    CHECK(plat_mem_state(base + 3 * G, base + 16 * G, &end) == PLAT_PROT_READ && end == base + 4 * G);
    CHECK(plat_mem_state(base + 2 * G, base + 16 * G, &end) == PLAT_PROT_RW && end == base + 3 * G);
    CHECK(plat_mem_commit(base + 2 * G, 4 * G) && p[G] == 0xab);   // recommit keeps contents and protection
    CHECK(plat_mem_state(base + 3 * G, base + 16 * G, &end) == PLAT_PROT_READ);
    CHECK(plat_mem_protect(base + 3 * G, G, PLAT_PROT_RW));
    CHECK(plat_mem_protect(base + 5 * G, G, PLAT_PROT_NONE) &&
          plat_mem_state(base + 5 * G, base + 16 * G, &end) == PLAT_PROT_NONE && !plat_mem_readable(base + 5 * G, 1));

    uint8_t buf[16];
    CHECK(plat_mem_read(base + 2 * G, buf, sizeof buf) && buf[0] == 0xab);
    CHECK(!plat_mem_read(base + 5 * G, buf, sizeof buf));
    CHECK(!plat_mem_read(0x10, buf, sizeof buf));          // unmapped: 0, no fault

    CHECK(plat_mem_decommit(base + 2 * G, 4 * G));
    CHECK(plat_mem_state(base + 2 * G, base + 16 * G, &end) == PLAT_MEM_RESERVED);
    CHECK(plat_mem_commit(base + 2 * G, G) && p[0] == 0 && p[G - 1] == 0);   // contents were dropped

    void *a = plat_mem_alloc(3 * G + 1);                   // rounds up to the granule, zero, writable
    CHECK(a && ((uintptr_t)a % G) == 0);
    if (a) {
        CHECK(((unsigned char *)a)[0] == 0 && ((unsigned char *)a)[4 * G - 1] == 0);
        memset(a, 1, 4 * G);
        CHECK(plat_mem_state((uint64_t)(uintptr_t)a, (uint64_t)(uintptr_t)a + 4 * G, &end) == PLAT_PROT_RW);
        CHECK(plat_mem_protect((uint64_t)(uintptr_t)a, 4 * G, PLAT_PROT_READ));   // the dispatch table is sealed so
        CHECK(plat_mem_state((uint64_t)(uintptr_t)a, (uint64_t)(uintptr_t)a + 1, &end) == PLAT_PROT_READ);
    }
    CHECK(plat_mem_alloc(0) == NULL);

    CHECK(plat_mem_written(base, G, NULL, 0, 0) == UINT64_MAX);   // writes not tracked, and it says so
    plat_mem_fault_reads(1);
    plat_mem_fault_hook(NULL);
    printf("%s memory adapter (granule %llu): reserve, commit, decommit, protect, state, alloc, read; failures=%d\n",
           failures ? "FAIL" : "PASS", (unsigned long long)G, failures);
    return failures != 0;
}
