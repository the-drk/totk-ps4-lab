// Host-only linker fault injection for the fiber adapter: allocation, mapping, guard and
// unmapping failures must return NULL or retain ownership, never leak accounting or crash.
#include "platform.h"
#include "lab_fiber.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

static int fail_calloc, fail_mmap, fail_mprotect, fail_munmap;
static size_t unmapped_bytes;
void *__real_calloc(size_t count, size_t size);
void *__real_mmap(void *address, size_t bytes, int protection, int flags, int fd, off_t offset);
int __real_mprotect(void *address, size_t bytes, int protection);
int __real_munmap(void *address, size_t bytes);
void *__wrap_calloc(size_t count, size_t size) {
    if (fail_calloc) { errno = ENOMEM; return NULL; }
    return __real_calloc(count, size);
}
void *__wrap_mmap(void *address, size_t bytes, int protection, int flags, int fd, off_t offset) {
    if (fail_mmap) { errno = ENOMEM; return MAP_FAILED; }
    return __real_mmap(address, bytes, protection, flags, fd, offset);
}
int __wrap_mprotect(void *address, size_t bytes, int protection) {
    if (fail_mprotect) { errno = ENOMEM; return -1; }
    return __real_mprotect(address, bytes, protection);
}
int __wrap_munmap(void *address, size_t bytes) {
    if (fail_munmap) { errno = EBUSY; return -1; }
    unmapped_bytes += bytes;
    return __real_munmap(address, bytes);
}

static void idle(void *arg) { (void)arg; }

int main(void) {
    int failures = 0;
    const size_t live0 = lab_fiber_live_count(), reserved0 = lab_fiber_reserved_bytes();
    const size_t size = 4 * lab_fiber_granule();

    fail_calloc = 1;
    failures += plat_fiber_new(size, idle, NULL) != NULL;
    fail_calloc = 0;
    failures += lab_fiber_live_count() != live0 || lab_fiber_reserved_bytes() != reserved0;

    fail_mmap = 1;
    failures += plat_fiber_new(size, idle, NULL) != NULL;
    fail_mmap = 0;
    failures += lab_fiber_live_count() != live0 || lab_fiber_reserved_bytes() != reserved0;

    // No guard, no fiber: the mapping made before the failed mprotect must be given back.
    fail_mprotect = 1;
    unmapped_bytes = 0;
    failures += plat_fiber_new(size, idle, NULL) != NULL;
    fail_mprotect = 0;
    failures += unmapped_bytes != size;
    failures += lab_fiber_live_count() != live0 || lab_fiber_reserved_bytes() != reserved0;

    // A failed unmap keeps ownership and accounting; a retry after recovery releases it.
    PlatFiber *fiber = plat_fiber_new(size, idle, NULL);
    failures += !fiber || lab_fiber_live_count() != live0 + 1 || lab_fiber_reserved_bytes() != reserved0 + size;
    void *base = NULL;
    size_t bytes = 0, guard = 0;
    failures += !fiber || !lab_fiber_stack_info(fiber, &base, &bytes, &guard) || bytes != size;
    fail_munmap = 1;
    plat_fiber_free(fiber);
    fail_munmap = 0;
    failures += lab_fiber_live_count() != live0 + 1 || lab_fiber_reserved_bytes() != reserved0 + size;
    void *base_after = NULL;
    failures += !lab_fiber_stack_info(fiber, &base_after, NULL, NULL) || base_after != base;
    plat_fiber_free(fiber);
    failures += lab_fiber_live_count() != live0 || lab_fiber_reserved_bytes() != reserved0;

    printf("%s fiber injected calloc/mmap/mprotect/munmap failures; failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
