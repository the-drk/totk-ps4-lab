// Original virtual-memory adapter for the pinned runtime's plat_mem_* API (platform.h). Reservations are
// PROT_NONE mappings at the exact address; commit/decommit/protect are mprotect; a page-state table per
// reservation answers plat_mem_state without touching the pages.
//
// Two granules. The LOGICAL one is 4 KiB, what the runtime assumes: reserve, commit, decommit, protect and state
// all work at it. The HARDWARE one is TOTK_LAB_MEM_GRANULE (default 4096; a console build uses 16384, the Orbis
// page). When hardware pages are larger, a page's real protection is the most permissive of its logical pages
// (so a 4 KiB page sealed read-only next to a writable one is NOT write-protected in hardware; its logical state
// still reads read-only). A decommitted logical page inside a still-used hardware page is zeroed by hand.
// The runtime must therefore never rely on a fault from a sub-hardware-page protection. docs/MEMORY-CONTRACT.md.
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
#define L ((uint64_t)4096)
#define LIMIT39 (UINT64_C(1) << 39)
enum { ST_RESERVED = -1, ST_NONE = 0, ST_READ = 1, ST_RW = 2 };   // plus PLAT_PROT_* for committed pages

typedef struct { uint64_t base, size; int8_t *st; } Range;
static Range *ranges;
static size_t nranges, cap_ranges;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int (*fault_hook)(uint64_t);

static uint64_t hw(void) {
    static uint64_t g;
    if (!g) {
        const uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE);
        g = TOTK_LAB_MEM_GRANULE > page ? TOTK_LAB_MEM_GRANULE : page;
    }
    return g;
}
static uint64_t down(uint64_t a) { return a / hw() * hw(); }
static uint64_t up(uint64_t a) { return (a + hw() - 1) / hw() * hw(); }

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
    int8_t *st = malloc((size_t)(size / L));
    if (!st) return 0;
    memset(st, initial, (size_t)(size / L));
    int hit;
    size_t i = find(base, &hit);
    memmove(ranges + i + 1, ranges + i, (nranges - i) * sizeof *ranges);
    ranges[i] = (Range){base, size, st};
    ++nranges;
    return 1;
}

static int aligned(uint64_t addr, uint64_t n) { return n && !(addr % L) && !(n % L) && addr + n > addr; }

// The logical state of the page at addr, or ST_RESERVED for a page that is not ours (treated as inaccessible).
static int8_t logical(uint64_t addr) {
    int hit;
    size_t i = find(addr, &hit);
    return hit ? ranges[i].st[(addr - ranges[i].base) / L] : (int8_t)ST_RESERVED;
}

// Hardware protection of the hardware page at h: the most permissive of its logical pages. Lock held.
static int hw_sync_page(uint64_t h) {
    int8_t best = ST_NONE;
    for (uint64_t a = h; a < h + hw(); a += L) {
        const int8_t s = logical(a);
        if (s > best) best = s;
    }
    return mprotect((void *)(uintptr_t)h, (size_t)hw(), best == ST_RW ? PROT_READ | PROT_WRITE : best == ST_READ ? PROT_READ : PROT_NONE) == 0;
}

static int hw_sync(uint64_t addr, uint64_t n) {
    for (uint64_t h = down(addr); h < up(addr + n); h += hw())
        if (!hw_sync_page(h)) return 0;
    return 1;
}

int plat_mem_reserve(uint64_t addr, uint64_t n, int watch) {
    (void)watch;   // not tracked: plat_mem_written says so
    if (!aligned(addr, n) || addr + n > LIMIT39 || addr == 0) return 0;
    pthread_mutex_lock(&lock);
    int ok = 0;
    if (!overlaps(addr, n)) {
        // Map whole hardware pages. One already holding part of a neighbouring range of ours is mapped.
        uint64_t lo = down(addr), hi = up(addr + n);
        int hit;
        size_t i = find(addr, &hit);
        if (i > 0 && ranges[i - 1].base + ranges[i - 1].size > lo) lo += hw();
        if (i < nranges && ranges[i].base < hi) hi -= hw();
        void *p = MAP_FAILED;
        if (lo >= hi) p = (void *)(uintptr_t)lo;   // nothing new to map
        else {
            p = mmap((void *)(uintptr_t)lo, (size_t)(hi - lo), PROT_NONE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
            if (p != MAP_FAILED && (uint64_t)(uintptr_t)p != lo) { munmap(p, (size_t)(hi - lo)); p = MAP_FAILED; }
        }
        if (p != MAP_FAILED) {
            ok = add_range(addr, n, ST_RESERVED);
            if (!ok && lo < hi) munmap(p, (size_t)(hi - lo));
        }
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

void *plat_mem_alloc(size_t n) {
    if (!n || n > SIZE_MAX - 2 * hw()) return NULL;
    n = (size_t)up(n);
    // Over-map by one hardware page so a hardware granule larger than the host page can be aligned; trim the slack.
    uint8_t *raw = mmap(NULL, n + hw(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (raw == MAP_FAILED) return NULL;
    uint8_t *p = (uint8_t *)up((uintptr_t)raw);
    if (p > raw) munmap(raw, (size_t)(p - raw));
    if (p + n < raw + n + hw()) munmap(p + n, (size_t)(raw + n + hw() - (p + n)));
    pthread_mutex_lock(&lock);
    int ok = add_range((uint64_t)(uintptr_t)p, n, ST_RW);
    pthread_mutex_unlock(&lock);
    if (!ok) { munmap(p, n); return NULL; }
    return p;
}

// [addr, addr+n) must lie inside ONE range. need_committed: every page already committed. Lock held.
static Range *within(uint64_t addr, uint64_t n, int need_committed) {
    if (!aligned(addr, n)) return NULL;
    int hit;
    size_t i = find(addr, &hit);
    if (!hit || addr + n > ranges[i].base + ranges[i].size) return NULL;
    Range *r = &ranges[i];
    if (need_committed)
        for (uint64_t a = addr; a < addr + n; a += L)
            if (r->st[(a - r->base) / L] == ST_RESERVED) return NULL;
    return r;
}

static void set_states(Range *r, uint64_t addr, uint64_t n, int8_t v) {
    memset(r->st + (addr - r->base) / L, v, (size_t)(n / L));
}

int plat_mem_commit(uint64_t addr, size_t n) {
    pthread_mutex_lock(&lock);
    Range *r = within(addr, n, 0);
    int ok = 0;
    if (r) {
        // Reserved pages become read-write; committed ones keep contents and protection. Logical pages that are
        // not committed always hold zeros in hardware (decommit guarantees it), so new pages read zero.
        for (uint64_t a = addr; a < addr + n; a += L) {
            int8_t *s = &r->st[(a - r->base) / L];
            if (*s == ST_RESERVED) *s = ST_RW;
        }
        ok = hw_sync(addr, n);
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

int plat_mem_decommit(uint64_t addr, uint64_t n) {
    pthread_mutex_lock(&lock);
    Range *r = within(addr, n, 0);
    int ok = 0;
    if (r) {
        set_states(r, addr, n, ST_RESERVED);
        ok = 1;
        for (uint64_t h = down(addr); h < up(addr + n) && ok; h += hw()) {
            int in_use = 0;
            for (uint64_t a = h; a < h + hw(); a += L)
                if (logical(a) >= ST_NONE) in_use = 1;
            if (!in_use) {   // nothing committed is left on this hardware page: drop it
                ok = madvise((void *)(uintptr_t)h, (size_t)hw(), MADV_DONTNEED) == 0 && hw_sync_page(h);
                continue;
            }
            // Others stay: zero the pages that were decommitted by hand (the hardware page must be writable).
            ok = mprotect((void *)(uintptr_t)h, (size_t)hw(), PROT_READ | PROT_WRITE) == 0;
            for (uint64_t a = h < addr ? addr : h; ok && a < h + hw() && a < addr + n; a += L)
                memset((void *)(uintptr_t)a, 0, (size_t)L);
            ok = ok && hw_sync_page(h);
        }
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

int plat_mem_protect(uint64_t addr, uint64_t n, int prot) {
    if (prot != PLAT_PROT_NONE && prot != PLAT_PROT_READ && prot != PLAT_PROT_RW) return 0;
    pthread_mutex_lock(&lock);
    Range *r = within(addr, n, 1);
    int ok = 0;
    if (r) {
        set_states(r, addr, n, (int8_t)prot);
        ok = hw_sync(addr, n);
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
        uint64_t page = (addr - r->base) / L;
        int8_t s = r->st[page];
        state = s == ST_RESERVED ? PLAT_MEM_RESERVED : s;
        e = r->base + (page + 1) * L;
        while (e < end_of_range && r->st[(e - r->base) / L] == s) e += L;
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
    for (uint64_t a = addr & ~(L - 1); a < addr + n; a += L) {
        const int8_t s = logical(a);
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
