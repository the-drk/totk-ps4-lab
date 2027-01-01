#define _GNU_SOURCE
#include "readable_linux.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    uint8_t *map = mmap(NULL, 3 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(map != MAP_FAILED);
    memset(map, 0x5a, 3 * page);
    uint64_t base = (uintptr_t)map;

    uint8_t byte = 0;
    CHECK(!plat_mem_read(base, &byte, SIZE_MAX));
    CHECK(!plat_mem_read(UINT64_MAX, &byte, 2));
    CHECK(!plat_mem_readable(UINT64_MAX - 7, 16));
    errno = 0;
    const int can_read = plat_mem_read(base, &byte, 1);
    if (!can_read && errno == ENOSYS) {
        CHECK(!plat_mem_readable(base, 3 * page));
        CHECK(!munmap(map, 3 * page));
        puts("SKIP readable contract: process_vm_readv unavailable, failed closed");
        return 77;
    }
    CHECK(can_read && byte == 0x5a);
    CHECK(plat_mem_readable(base, 3 * page));
    CHECK(plat_mem_readable(base + page - 8, 16));          // straddles two pages
    CHECK(plat_mem_readable(base, 0));

    CHECK(!mprotect(map + page, page, PROT_NONE));
    CHECK(plat_mem_readable(base, page));                   // ends at the guard
    CHECK(!plat_mem_readable(base + page - 8, 16));         // runs into it
    CHECK(!plat_mem_readable(base + page, 1));
    CHECK(!plat_mem_readable(base, 3 * page));              // readable at both ends only
    CHECK(plat_mem_readable(base + 2 * page, page));

    uint8_t out[4] = {0};
    CHECK(plat_mem_read(base, out, sizeof out) && out[3] == 0x5a);
    CHECK(!plat_mem_read(base + page - 2, out, sizeof out));  // partial copy is a failure

    CHECK(!munmap(map, 3 * page));
    CHECK(!plat_mem_readable(base, 1));
    CHECK(!plat_mem_readable(0, 16));
    CHECK(!plat_mem_readable(UINT64_MAX, 1));
    CHECK(!plat_mem_readable(UINT64_MAX - 7, 16));          // wraps
    CHECK(!plat_mem_readable(8, UINT64_MAX));               // wraps
    puts("PASS readable contract");
    return 0;
}
