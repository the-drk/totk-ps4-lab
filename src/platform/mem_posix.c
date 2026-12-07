// Original virtual-memory adapter for the pinned runtime's plat_mem_* API (platform.h). Reservations are
// PROT_NONE mappings at the exact address; commit/decommit/protect are mprotect; a page-state table per
// reservation answers plat_mem_state without touching the pages.
//
// Granule: TOTK_LAB_MEM_GRANULE (default 4096, what the runtime assumes). A console build would use 16384
// (Orbis pages). Requests not aligned to the granule FAIL instead of being rounded: the runtime protects single
// 4 KiB pages (cheats, dispatch patching, plugin init), which a 16 KiB granule cannot do. That conflict is
// recorded in docs/MEMORY-CONTRACT.md and must be resolved before the runtime can run on the console.
//
// Deliberately not done: write watch (plat_mem_written reports "not tracked"), and the write-fault hook is
// stored but never called, because installing a SIGSEGV handler conflicts with the crash handlers (risk R5).
// plat_mem_readable / plat_mem_read only vouch for memory this adapter manages.
#define _GNU_SOURCE
#include "platform.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef TOTK_LAB_MEM_GRANULE
#define TOTK_LAB_MEM_GRANULE 4096u
#endif
#define GRAN ((uint64_t)TOTK_LAB_MEM_GRANULE)
#define LIMIT39 (UINT64_C(1) << 39)
enum { ST_RESERVED = -1, ST_NONE = 0, ST_READ = 1, ST_RW = 2 };   // plus PLAT_PROT_* for committed pages

typedef struct { uint64_t base, size; int8_t *st; } Range;
static Range *ranges;
static size_t nranges, cap_ranges;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int (*fault_hook)(uint64_t);

static int host_ok(void) { return (uint64_t)sysconf(_SC_PAGESIZE) <= GRAN && GRAN % (uint64_t)sysconf(_SC_PAGESIZE) == 0; }

// Index of the range holding addr, or the insertion point (with *hit = 0).
static size_t find(uint64_t addr, int *hit) {
    size_t lo = 0, hi = nranges;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (addr < ranges[mid].base) hi = mid;
        else if (addr >= ranges[mid].base + ranges[mid].size) lo = mid + 1;
        else { *hit = 1; return mid; }
    }
    *hit = 0;
    return lo;
}

static int overlaps(uint64_t addr, uint64_t n) {
    int hit;
    size_t i = find(addr, &hit);
    if (hit) return 1;
    return i < nranges && ranges[i].base < addr + n;
}

static int add_range(uint64_t base, uint64_t size, int8_t initial) {   // lock held; maps already made
    if (nranges == cap_ranges) {
        size_t nc = cap_ranges ? cap_ranges * 2 : 16;
        Range *r = realloc(ranges, nc * sizeof *r);
        if (!r) return 0;
        ranges = r, cap_ranges = nc;
    }
    int8_t *st = malloc((size_t)(size / GRAN));
    if (!st) return 0;
    memset(st, initial, (size_t)(size / GRAN));
    int hit;
    size_t i = find(base, &hit);
    memmove(ranges + i + 1, ranges + i, (nranges - i) * sizeof *ranges);
    ranges[i] = (Range){base, size, st};
    ++nranges;
    return 1;
}

static int aligned(uint64_t addr, uint64_t n) { return n && !(addr % GRAN) && !(n % GRAN) && addr + n > addr; }

int plat_mem_reserve(uint64_t addr, uint64_t n, int watch) {
    (void)watch;   // not tracked: plat_mem_written says so
    if (!host_ok() || !aligned(addr, n) || addr + n > LIMIT39 || addr == 0) return 0;
    pthread_mutex_lock(&lock);
    int ok = 0;
    if (!overlaps(addr, n)) {
        void *p = mmap((void *)(uintptr_t)addr, (size_t)n, PROT_NONE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
        if (p != MAP_FAILED && (uint64_t)(uintptr_t)p != addr) { munmap(p, (size_t)n); p = MAP_FAILED; }
        if (p != MAP_FAILED) {
            ok = add_range(addr, n, ST_RESERVED);
            if (!ok) munmap(p, (size_t)n);
        }
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

void *plat_mem_alloc(size_t n) {
    if (!n || !host_ok() || n > SIZE_MAX - GRAN) return NULL;
    n = (n + GRAN - 1) / GRAN * GRAN;
    // Over-map by one granule so a granule larger than the host page can still be aligned, then trim the slack.
    uint8_t *raw = mmap(NULL, n + GRAN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (raw == MAP_FAILED) return NULL;
    uint8_t *p = (uint8_t *)(((uintptr_t)raw + GRAN - 1) / GRAN * GRAN);
    if (p > raw) munmap(raw, (size_t)(p - raw));
    if (p + n < raw + n + GRAN) munmap(p + n, (size_t)(raw + n + GRAN - (p + n)));
    pthread_mutex_lock(&lock);
    int ok = add_range((uint64_t)(uintptr_t)p, n, ST_RW);
    pthread_mutex_unlock(&lock);
    if (!ok) { munmap(p, n); return NULL; }
    return p;
}

// Applies fn to every page of [addr, addr+n), which must lie inside ONE range. need_committed: every page
// must already be committed. Lock held.
static Range *within(uint64_t addr, uint64_t n, int need_committed) {
    if (!aligned(addr, n)) return NULL;
    int hit;
    size_t i = find(addr, &hit);
    if (!hit || addr + n > ranges[i].base + ranges[i].size) return NULL;
    Range *r = &ranges[i];
    if (need_committed)
        for (uint64_t a = addr; a < addr + n; a += GRAN)
            if (r->st[(a - r->base) / GRAN] == ST_RESERVED) return NULL;
    return r;
}

static void set_states(Range *r, uint64_t addr, uint64_t n, int8_t v) {
    memset(r->st + (addr - r->base) / GRAN, v, (size_t)(n / GRAN));
}

int plat_mem_commit(uint64_t addr, size_t n) {
    pthread_mutex_lock(&lock);
    Range *r = within(addr, n, 0);
    int ok = 0;
    if (r) {
        // Pages already committed keep their contents and protection; only reserved pages become read-write.
        ok = 1;
        for (uint64_t a = addr; a < addr + n && ok; a += GRAN) {
            int8_t *s = &r->st[(a - r->base) / GRAN];
            if (*s != ST_RESERVED) continue;
            if (mprotect((void *)(uintptr_t)a, (size_t)GRAN, PROT_READ | PROT_WRITE)) ok = 0;
            else *s = ST_RW;
        }
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

int plat_mem_decommit(uint64_t addr, uint64_t n) {
    pthread_mutex_lock(&lock);
    Range *r = within(addr, n, 0);
    int ok = 0;
    if (r && !madvise((void *)(uintptr_t)addr, (size_t)n, MADV_DONTNEED) &&
        !mprotect((void *)(uintptr_t)addr, (size_t)n, PROT_NONE)) {
        set_states(r, addr, n, ST_RESERVED);
        ok = 1;
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

int plat_mem_protect(uint64_t addr, uint64_t n, int prot) {
    if (prot != PLAT_PROT_NONE && prot != PLAT_PROT_READ && prot != PLAT_PROT_RW) return 0;
    pthread_mutex_lock(&lock);
    Range *r = within(addr, n, 1);
    int ok = 0;
    if (r && !mprotect((void *)(uintptr_t)addr, (size_t)n,
                       prot == PLAT_PROT_RW ? PROT_READ | PROT_WRITE : prot == PLAT_PROT_READ ? PROT_READ : PROT_NONE)) {
        set_states(r, addr, n, (int8_t)prot);
        ok = 1;
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

int plat_mem_state(uint64_t addr, uint64_t limit, uint64_t *end) {
    pthread_mutex_lock(&lock);
    int hit;
    size_t i = find(addr, &hit);
    int state;
    uint64_t e;
    if (!hit) {
        state = PLAT_MEM_FREE;
        e = i < nranges ? ranges[i].base : UINT64_MAX;   // up to the next range of ours
    } else {
        Range *r = &ranges[i];
        const uint64_t end_of_range = r->base + r->size;
        uint64_t page = (addr - r->base) / GRAN;
        int8_t s = r->st[page];
        state = s == ST_RESERVED ? PLAT_MEM_RESERVED : s;
        e = r->base + (page + 1) * GRAN;
        while (e < end_of_range && r->st[(e - r->base) / GRAN] == s) e += GRAN;
    }
    pthread_mutex_unlock(&lock);
    if (e > limit) e = limit;
    if (end) *end = e;
    return state;
}

uint64_t plat_mem_written(uint64_t addr, uint64_t n, uint64_t *pages, uint64_t max, int reset) {
    (void)addr, (void)n, (void)pages, (void)max, (void)reset;
    return UINT64_MAX;   // writes are not tracked on this adapter
}

void plat_mem_fault_hook(int (*fn)(uint64_t addr)) { fault_hook = fn; (void)fault_hook; }   // never invoked: R5
void plat_mem_fault_reads(int on) { (void)on; }

// True when every page of [addr, addr+n) is committed readable memory managed here. Lock held.
static int readable_locked(uint64_t addr, uint64_t n) {
    if (!n) return 1;
    if (addr + n < addr) return 0;
    for (uint64_t a = addr & ~(GRAN - 1); a < addr + n; a += GRAN) {
        int hit;
        size_t i = find(a, &hit);
        if (!hit) return 0;
        int8_t s = ranges[i].st[(a - ranges[i].base) / GRAN];
        if (s != ST_READ && s != ST_RW) return 0;
    }
    return 1;
}

int plat_mem_readable(uint64_t addr, uint64_t n) {
    pthread_mutex_lock(&lock);
    int ok = readable_locked(addr, n);
    pthread_mutex_unlock(&lock);
    return ok;
}

int plat_mem_read(uint64_t addr, void *out, size_t n) {
    if (!out && n) return 0;
    pthread_mutex_lock(&lock);   // held across the copy so a decommit cannot race it
    int ok = readable_locked(addr, n);
    if (ok && n) memcpy(out, (const void *)(uintptr_t)addr, n);
    pthread_mutex_unlock(&lock);
    return ok;
}
