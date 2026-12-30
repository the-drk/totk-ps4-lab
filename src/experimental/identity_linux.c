// Hosted module and CPU identity for pinned runtime experiments. No Orbis API
// or process-affinity change is implied by Linux loader and scheduler queries.
#define _GNU_SOURCE
#include "platform.h"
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
