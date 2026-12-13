// Native allocation failure/rollback and modeled 16 KiB alignment, not PS4 proof.
#include "platform.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
static int fault, mappings, releases, entries, freed;
static size_t requested;
void *__real_malloc(size_t);
void *__wrap_malloc(size_t n) {
    if (fault == 1) return NULL;
    void *p = __real_malloc(n);
    if (p) ++entries;
    return p;
}
void __real_free(void *);
void __wrap_free(void *p) { if (p) ++freed; __real_free(p); }
long __real_sysconf(int);
long __wrap_sysconf(int name) {
    if (name == _SC_PAGESIZE) {
        if (fault == 2) return -1;
        if (fault == 3) return 3000;
        if (fault == 7) return 16384;
    }
    return __real_sysconf(name);
}
void *__real_mmap(void *, size_t, int, int, int, off_t);
void *__wrap_mmap(void *p, size_t n, int prot, int flags, int fd, off_t off) {
    requested = n;
    if (fault == 4) { errno = ENOMEM; return MAP_FAILED; }
    void *out = __real_mmap(p, n, prot, flags, fd, off);
    if (out != MAP_FAILED) ++mappings;
    return out;
}
int __real_mprotect(void *, size_t, int);
int __wrap_mprotect(void *p, size_t n, int prot) {
    ++releases;
    if (fault == 5) { errno = EACCES; return -1; }
    return __real_mprotect(p, n, prot);
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL fault %d line %d: %s\n", fault, __LINE__, #x); return 1; } } while (0)
int main(void) {
    size_t page = (size_t)__real_sysconf(_SC_PAGESIZE);
    for (fault = 1; fault <= 4; ++fault) {
        int before = entries, released = freed;
        REQUIRE(!plat_mem_alloc(page) && !mappings);
        REQUIRE(entries - before == freed - released);
    }
    fault = 0;
    unsigned char *p = plat_mem_alloc(page + 1);
    REQUIRE(p && mappings == 1 && requested == page * 2);
    p[0] = 19;
    fault = 5;
    REQUIRE(!plat_mem_protect((uintptr_t)p, page, PLAT_PROT_READ) && releases == 1);
    p[0] = 20; // failed native transition did not secretly seal the page
    fault = 0;
    REQUIRE(plat_mem_protect((uintptr_t)p, page, PLAT_PROT_READ) && p[0] == 20);
    REQUIRE(plat_mem_protect((uintptr_t)p, page, PLAT_PROT_RW));
    fault = 7;
    int before = releases;
    // Model native granularity only: the underlying host is still Linux.
    REQUIRE(!plat_mem_protect((uintptr_t)p, 4096, PLAT_PROT_READ) && releases == before);
    unsigned char *large = plat_mem_alloc(16385);
    REQUIRE(large && requested == 32768);
    for (size_t i = 0; i < requested; ++i) REQUIRE(!large[i]);
    fault = 0;
    REQUIRE(entries - freed == mappings);
    puts("PASS native memory rollback, syscall failures, exact rounding and modeled 16 KiB rejection");
    return 0;
}
