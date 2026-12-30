#include "native_arena16.h"
#include "native_vm16.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

// Side metadata never occupies guest memory. Each start records the exact
// request, with SIZE_MAX in subsequent slots and zero for available space.
enum { SLOT = 512 };
struct LabArena16 {
    pthread_mutex_t gate;
    LabNativeVm16 *vm;
    uintptr_t base;
    size_t slots;
    LabArenaStats16 stats;
    size_t sizes[];
};

static void checked(int rc) { if (rc) abort(); }
static size_t slots_for(size_t bytes) { return 1 + (bytes - 1) / SLOT; }

LabArena16 *lab_arena16_create(uintptr_t base, size_t bytes) {
    const uint64_t end = UINT64_C(1) << 39;
    if (!base || base >= end || !bytes || bytes > end - base ||
        base % LAB_VM16_PAGE || bytes % LAB_VM16_PAGE) return NULL;
    LabArena16 *a = calloc(1, sizeof(*a) + bytes / SLOT * sizeof(size_t));
    if (!a) return NULL;
    a->base = base;
    a->slots = bytes / SLOT;
    a->vm = lab_vm16_reserve(base, bytes, 0);
    if (!a->vm || !lab_vm16_commit(a->vm, 0, bytes) || pthread_mutex_init(&a->gate, NULL)) {
        if (a->vm && !lab_vm16_free(a->vm)) abort();
        free(a);
        return NULL;
    }
    return a;
}

void *lab_arena16_alloc(LabArena16 *a, size_t bytes, size_t alignment) {
    if (!a || !bytes || bytes > a->slots * SLOT || !alignment ||
        alignment > 65536 || (alignment & (alignment - 1))) return NULL;
    size_t count = slots_for(bytes);
    void *ptr = NULL;
    checked(pthread_mutex_lock(&a->gate));
    for (size_t i = 0; i <= a->slots - count; ++i) {
        uintptr_t addr = a->base + i * SLOT;
        if (addr % alignment) continue;
        size_t n = 0;
        while (n < count && !a->sizes[i + n]) ++n;
        if (n < count) {
            i += n; // skip through the obstructing slot
            continue;
        }
        a->sizes[i] = bytes;
        for (size_t j = 1; j < count; ++j) a->sizes[i + j] = SIZE_MAX;
        ++a->stats.live;
        a->stats.occupied += count * SLOT;
        if (a->stats.peak < a->stats.occupied) a->stats.peak = a->stats.occupied;
        ptr = (void *)addr;
        break;
    }
    checked(pthread_mutex_unlock(&a->gate));
    if (ptr) memset(ptr, 0, count * SLOT);
    return ptr;
}

int lab_arena16_release(LabArena16 *a, void *ptr, size_t bytes) {
    if (!a || !bytes || bytes > a->slots * SLOT || (uintptr_t)ptr < a->base) return 0;
    uintptr_t offset = (uintptr_t)ptr - a->base;
    if (offset % SLOT || offset / SLOT >= a->slots) return 0;
    size_t i = offset / SLOT;
    checked(pthread_mutex_lock(&a->gate));
    int match = a->sizes[i] == bytes;
    if (match) {
        size_t count = slots_for(bytes);
        memset(a->sizes + i, 0, count * sizeof(size_t));
        --a->stats.live;
        a->stats.occupied -= count * SLOT;
    }
    checked(pthread_mutex_unlock(&a->gate));
    return match;
}

LabArenaStats16 lab_arena16_stats(LabArena16 *a) {
    checked(pthread_mutex_lock(&a->gate));
    LabArenaStats16 result = a->stats;
    checked(pthread_mutex_unlock(&a->gate));
    return result;
}

int lab_arena16_destroy(LabArena16 *a) {
    if (!a || a->stats.live || !lab_vm16_free(a->vm)) return 0;
    checked(pthread_mutex_destroy(&a->gate));
    free(a);
    return 1;
}
