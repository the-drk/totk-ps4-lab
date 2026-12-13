// Hosted 16 KiB allocation/protection model, not a console memory backend.
// Only this executable's mmap/sysconf references are wrapped. Linux still owns
// the mappings and mprotect; no fault handlers or fixed mappings are installed.
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

extern long __real_sysconf(int name);
extern void *__real_mmap(void *, size_t, int, int, int, off_t);

long __wrap_sysconf(int name) {
    return name == _SC_PAGESIZE ? 16384 : __real_sysconf(name);
}

void *__wrap_mmap(void *address, size_t bytes, int protection, int flags, int fd, off_t offset) {
    const size_t page = 16384;
    // This fixture supports exactly the adapter's anonymous non-fixed calls.
    if (address || !bytes || bytes % page || bytes > SIZE_MAX - page
        || flags != (MAP_PRIVATE | MAP_ANONYMOUS) || fd != -1 || offset)
        return MAP_FAILED;
    long host = __real_sysconf(_SC_PAGESIZE);
    if (host <= 0 || page % (size_t)host) return MAP_FAILED;
    void *raw = __real_mmap(NULL, bytes + page, protection, flags, fd, offset);
    if (raw == MAP_FAILED) return raw;
    uintptr_t start = (uintptr_t)raw;
    uintptr_t aligned = (start + page - 1) & ~(uintptr_t)(page - 1);
    size_t prefix = aligned - start;
    size_t suffix = page - prefix;
    // These ranges are host-page aligned and owned solely by this fixture.
    if (prefix && munmap(raw, prefix)) __builtin_trap();
    if (suffix && munmap((void *)(aligned + bytes), suffix)) __builtin_trap();
    return (void *)aligned;
}
