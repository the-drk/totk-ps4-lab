#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#include "platform.h"
#if defined(__ORBIS__) || defined(LAB_ORBIS_IDENTITY_TEST)
#include "identity_orbis.h"
#include <string.h>

// Both PS4 variants have eight logical processors. Only the effective
// affinity mask is suitable for sizing work on the calling thread.
uint32_t plat_cpu_count(void) { return 8; }

uint32_t plat_cpu_usable(void) {
    uint64_t mask = 0;
    void *thread = lab_self();
    if (!thread || lab_affinity(thread, &mask) || mask > 0xff) return 0;
    return (uint32_t)__builtin_popcountll(mask);
}

int plat_module_of(uintptr_t addr, char *name, size_t cap, uintptr_t *base) {
    if (!addr || !name || !cap || !base) return 0;
    enum { LIMIT = 256 };
    int32_t handles[LIMIT];
    size_t count = 0;
    if (lab_module_list(handles, LIMIT, &count) || count > LIMIT) return 0;
    for (size_t i = 0; i < count; ++i) {
        LabModuleInfo info = {.size = sizeof info};
        // A library can disappear between the list and detail queries.
        if (lab_module_info(handles[i], &info) || info.size != sizeof info ||
            !info.count || info.count > 4) continue;
        uintptr_t low = UINTPTR_MAX;
        int found = 0;
        for (uint32_t j = 0; j < info.count; ++j) {
            uintptr_t start = (uintptr_t)info.segments[j].address;
            uint32_t bytes = info.segments[j].bytes;
            if (!start || !bytes || bytes - 1u > UINTPTR_MAX - start) return 0;
            if (start < low) low = start;
            if (addr >= start && addr - start < bytes) found = 1;
        }
        if (!found) continue;
        if (!memchr(info.name, 0, sizeof info.name)) return 0;
        const char *slash = strrchr(info.name, '/');
        const char *leaf = slash ? slash + 1 : info.name;
        size_t n = strlen(leaf);
        if (!n || n >= cap) return 0;
        memcpy(name, leaf, n + 1);
        *base = low;
        return 1;
    }
    return 0;
}

uintptr_t plat_exe_base(void) {
    char name[256];
    uintptr_t base;
    if (!plat_module_of((uintptr_t)&plat_exe_base, name, sizeof name, &base)
        || strcmp(name, "eboot.bin")) return 0;
    return base;
}

int plat_exe_path(char *out, size_t cap) {
    // The packaged executable is at this mount only for an identified EBOOT.
    static const char path[] = "/app0/eboot.bin";
    if (!out || cap < sizeof path || !plat_exe_base()) return 0;
    memcpy(out, path, sizeof path);
    return 1;
}
#else
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <sched.h>
#include <string.h>
#include <unistd.h>

uint32_t plat_cpu_count(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 && (unsigned long)n <= UINT32_MAX ? (uint32_t)n : 0;
}

uint32_t plat_cpu_usable(void) {
    // The host may expose fewer CPUs to the task than are online. A kernel
    // mask wider than cpu_set_t must not silently truncate the effective set.
    for (int bits = CPU_SETSIZE; bits <= (1 << 20); bits *= 2) {
        size_t bytes = CPU_ALLOC_SIZE(bits);
        cpu_set_t *set = CPU_ALLOC(bits);
        if (!set) return 0;
        int rc = sched_getaffinity(0, bytes, set);
        int error = errno;
        uint32_t count = rc ? 0 : (uint32_t)CPU_COUNT_S(bytes, set);
        CPU_FREE(set);
        if (!rc || error != EINVAL) return count;
    }
    return 0;
}

int plat_exe_path(char *out, size_t cap) {
    if (!out || !cap) return 0;
    char path[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", path, sizeof(path));
    if (n <= 0 || (size_t)n >= sizeof(path) || (size_t)n >= cap) return 0;
    memcpy(out, path, (size_t)n);
    out[n] = '\0';
    return 1;
}

// This unit is linked directly into the executable, never a shared library.
uintptr_t plat_exe_base(void) {
    Dl_info info;
    return dladdr((const void *)&plat_exe_base, &info) ? (uintptr_t)info.dli_fbase : 0;
}

int plat_module_of(uintptr_t addr, char *name, size_t cap, uintptr_t *base) {
    Dl_info info;
    if (!addr || !name || !cap || !base || !dladdr((const void *)addr, &info)
        || !info.dli_fname || !info.dli_fbase) return 0;
    const char *slash = strrchr(info.dli_fname, '/');
    const char *leaf = slash ? slash + 1 : info.dli_fname;
    size_t bytes = strlen(leaf);
    if (!bytes || bytes >= cap) return 0;
    memcpy(name, leaf, bytes + 1);
    *base = (uintptr_t)info.dli_fbase;
    return 1;
}
#endif
