#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct { int permission; } Page;
struct LabNativeVm16 {
    unsigned char *base;
    size_t bytes, count;
    int watch;
    Page *pages;
    uint64_t *dirty;
};
_Static_assert(__atomic_always_lock_free(sizeof(uint64_t), 0), "fault bitmap atomics");
static int is_dirty(const LabNativeVm16 *vm, size_t index) {
    return (__atomic_load_n(&vm->dirty[index / 64], __ATOMIC_ACQUIRE) >> (index % 64)) & 1;
}
static int range(const LabNativeVm16 *vm, size_t offset, size_t bytes) {
    return vm && bytes && !(offset % LAB_VM16_PAGE) && !(bytes % LAB_VM16_PAGE)
        && offset < vm->bytes && bytes <= vm->bytes - offset;
}
static int native_permission(int permission) {
    return permission == LAB_VM16_RW ? PROT_READ | PROT_WRITE
         : permission == LAB_VM16_READ ? PROT_READ : PROT_NONE;
}
static int effective(const LabNativeVm16 *vm, size_t index, int permission) {
    if (permission == LAB_VM16_RW && vm->watch
        && !is_dirty(vm, index)) return PROT_READ;
    return native_permission(permission);
}
LabNativeVm16 *lab_vm16_reserve(uintptr_t exact, size_t bytes, int watch) {
    long native = sysconf(_SC_PAGESIZE);
    if (native <= 0 || native > LAB_VM16_PAGE || LAB_VM16_PAGE % native
        || !bytes || bytes % LAB_VM16_PAGE || bytes > SIZE_MAX - LAB_VM16_PAGE
        || (exact && (exact % LAB_VM16_PAGE || bytes > UINTPTR_MAX - exact))) return NULL;
    LabNativeVm16 *vm = calloc(1, sizeof(*vm));
    if (!vm) return NULL;
    vm->count = bytes / LAB_VM16_PAGE;
    vm->pages = calloc(vm->count, sizeof(*vm->pages));
    if (!vm->pages) { free(vm); return NULL; }
    if (watch) {
        vm->dirty = calloc((vm->count + 63) / 64, sizeof(*vm->dirty));
        if (!vm->dirty) { free(vm->pages); free(vm); return NULL; }
    }
    // A non-fixed hint never destroys a foreign mapping. Reject any relocation.
    // Unlike query-then-MAP_FIXED this remains collision-safe under races.
    size_t mapped = exact ? bytes : bytes + LAB_VM16_PAGE;
    void *raw = mmap((void *)exact, mapped, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (raw == MAP_FAILED) goto fail;
    if (exact && (uintptr_t)raw != exact) {
        if (munmap(raw, mapped)) abort();
        goto fail;
    }
    uintptr_t aligned = ((uintptr_t)raw + LAB_VM16_PAGE - 1) & ~(uintptr_t)(LAB_VM16_PAGE - 1);
    size_t prefix = aligned - (uintptr_t)raw;
    size_t suffix = mapped - prefix - bytes;
    if (prefix && munmap(raw, prefix)) abort();
    if (suffix && munmap((void *)(aligned + bytes), suffix)) abort();
    vm->base = (unsigned char *)aligned;
    vm->bytes = bytes;
    vm->watch = watch != 0;
    for (size_t i = 0; i < vm->count; ++i) vm->pages[i].permission = LAB_VM16_RESERVED;
    return vm;
fail:
    free(vm->dirty); free(vm->pages); free(vm); return NULL;
}
void *lab_vm16_base(const LabNativeVm16 *vm) { return vm ? vm->base : NULL; }
size_t lab_vm16_size(const LabNativeVm16 *vm) { return vm ? vm->bytes : 0; }
int lab_vm16_commit(LabNativeVm16 *vm, size_t offset, size_t bytes) {
    if (!range(vm, offset, bytes)) return 0;
    size_t first = offset / LAB_VM16_PAGE, end = first + bytes / LAB_VM16_PAGE;
    // Commit is only reserved -> RW; never silently resets a live page.
    for (size_t i = first; i < end; ++i)
        if (vm->pages[i].permission != LAB_VM16_RESERVED) return 0;
    int prot = vm->watch ? PROT_READ : PROT_READ | PROT_WRITE;
    if (mprotect(vm->base + offset, bytes, prot)) return 0;
    for (size_t i = first; i < end; ++i) vm->pages[i].permission = LAB_VM16_RW;
    return 1;
}
int lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int permission) {
    if (!range(vm, offset, bytes) || permission < LAB_VM16_NONE || permission > LAB_VM16_RW) return 0;
    size_t first = offset / LAB_VM16_PAGE, end = first + bytes / LAB_VM16_PAGE;
    for (size_t i = first; i < end; ++i)
        if (vm->pages[i].permission == LAB_VM16_RESERVED) return 0;
    // Batch identical effective protections, avoiding one syscall per page.
    // Once mutation starts an OS error is fatal: don't report success-shaped
    // metadata after an ambiguous/partial native protection failure.
    for (size_t i = first; i < end;) {
        int prot = effective(vm, i, permission);
        size_t j = i + 1;
        while (j < end && effective(vm, j, permission) == prot) ++j;
        if (mprotect(vm->base + i * LAB_VM16_PAGE, (j - i) * LAB_VM16_PAGE, prot)) abort();
        i = j;
    }
    for (size_t i = first; i < end; ++i) vm->pages[i].permission = permission;
    return 1;
}
int lab_vm16_decommit(LabNativeVm16 *vm, size_t offset, size_t bytes) {
    if (!range(vm, offset, bytes)) return 0;
    // Replace only our owned, quiescent interval. Fresh anonymous backing makes
    // zero-on-recommit independent of platform MADV_DONTNEED semantics.
    void *at = vm->base + offset;
    void *mapped = mmap(at, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (mapped != at) abort();
    size_t first = offset / LAB_VM16_PAGE, end = first + bytes / LAB_VM16_PAGE;
    for (size_t i = first; i < end; ++i) {
        vm->pages[i].permission = LAB_VM16_RESERVED;
        if (vm->watch) __atomic_fetch_and(&vm->dirty[i / 64], ~(UINT64_C(1) << (i % 64)), __ATOMIC_RELEASE);
    }
    return 1;
}
int lab_vm16_state(const LabNativeVm16 *vm, size_t offset, size_t *end) {
    if (!vm || !end || offset >= vm->bytes) return -2;
    size_t i = offset / LAB_VM16_PAGE;
    int permission = vm->pages[i].permission;
    while (++i < vm->count && vm->pages[i].permission == permission) {}
    *end = i * LAB_VM16_PAGE;
    return permission;
}
int lab_vm16_write_fault(LabNativeVm16 *vm, uintptr_t address, int is_write) {
    if (!vm || !vm->watch || !is_write || address < (uintptr_t)vm->base
        || address - (uintptr_t)vm->base >= vm->bytes) return 0;
    size_t index = (address - (uintptr_t)vm->base) / LAB_VM16_PAGE;
    if (vm->pages[index].permission != LAB_VM16_RW) return 0;
    // Concurrent handlers may capture the same first-write fault. Each must
    // finish mprotect before retrying, even if another already set dirty.
    __atomic_fetch_or(&vm->dirty[index / 64], UINT64_C(1) << (index % 64), __ATOMIC_RELEASE);
    return mprotect(vm->base + index * LAB_VM16_PAGE, LAB_VM16_PAGE, PROT_READ | PROT_WRITE) == 0;
}
static int accessible(const LabNativeVm16 *vm, size_t offset, size_t bytes, int write) {
    if (!vm || !bytes || offset >= vm->bytes || bytes > vm->bytes - offset) return 0;
    size_t first = offset / LAB_VM16_PAGE;
    size_t end = (offset + bytes - 1) / LAB_VM16_PAGE + 1;
    // Validate the entire byte span before dirty publication or unprotection.
    for (size_t i = first; i < end; ++i) {
        int permission = vm->pages[i].permission;
        if (permission != LAB_VM16_RW && (write || permission != LAB_VM16_READ)) return 0;
    }
    return 1;
}
int lab_vm16_can_read(const LabNativeVm16 *vm, size_t offset, size_t bytes) {
    return accessible(vm, offset, bytes, 0);
}
int lab_vm16_can_write(const LabNativeVm16 *vm, size_t offset, size_t bytes) {
    return accessible(vm, offset, bytes, 1);
}
int lab_vm16_prepare_write(LabNativeVm16 *vm, size_t offset, size_t bytes) {
    if (!lab_vm16_can_write(vm, offset, bytes)) return 0;
    if (!vm->watch) return 1;
    size_t first = offset / LAB_VM16_PAGE;
    size_t end = (offset + bytes - 1) / LAB_VM16_PAGE + 1;
    for (size_t word = first / 64; word <= (end - 1) / 64; ++word) {
        uint64_t mask = UINT64_MAX;
        if (word == first / 64) mask &= UINT64_MAX << (first % 64);
        if (word == (end - 1) / 64 && end % 64) mask &= (UINT64_C(1) << (end % 64)) - 1;
        __atomic_fetch_or(&vm->dirty[word], mask, __ATOMIC_RELEASE);
    }
    // A failed protection may be partial on some kernels. Fail closed rather
    // than hand a possibly writable/untracked buffer back as a clean failure.
    if (mprotect(vm->base + first * LAB_VM16_PAGE, (end - first) * LAB_VM16_PAGE,
                 PROT_READ | PROT_WRITE)) abort();
    return 1;
}
uint64_t lab_vm16_written(LabNativeVm16 *vm, size_t offset, size_t bytes,
                         uintptr_t *pages, size_t max, int reset) {
    if (!range(vm, offset, bytes) || !vm->watch || (max && !pages)) return UINT64_MAX;
    size_t end = (offset + bytes) / LAB_VM16_PAGE, count = 0;
    for (size_t i = offset / LAB_VM16_PAGE; i < end && count < max;) {
        // Skip 64 clean pages with one atomic load. Mask partial boundary words
        // and enumerate only set bits; do not scan every guest unit per frame.
        size_t word = i / 64;
        uint64_t bits = __atomic_load_n(&vm->dirty[word], __ATOMIC_ACQUIRE);
        bits &= UINT64_MAX << (i % 64);
        size_t word_end = end - word * 64;
        if (word_end < 64) bits &= (UINT64_C(1) << word_end) - 1;
        if (!bits) { i = (word + 1) * 64; continue; }
        i = word * 64 + (size_t)__builtin_ctzll(bits);
        pages[count++] = (uintptr_t)vm->base + i * LAB_VM16_PAGE;
        ++i;
    }
    if (reset) {
        // Quiescence lets us collect first, then rearm contiguous reported
        // pages with one syscall. Never include unreported capacity overflow.
        for (size_t n = 0; n < count;) {
            size_t index = (pages[n] - (uintptr_t)vm->base) / LAB_VM16_PAGE;
            int permission = vm->pages[index].permission;
            int prot = permission == LAB_VM16_RW ? PROT_READ : native_permission(permission);
            size_t next = n + 1;
#if !defined(LAB_VM16_SINGLE_PAGE_RESET)
            while (next < count && pages[next] == pages[next - 1] + LAB_VM16_PAGE) {
                size_t other = (pages[next] - (uintptr_t)vm->base) / LAB_VM16_PAGE;
                int p = vm->pages[other].permission;
                if ((p == LAB_VM16_RW ? PROT_READ : native_permission(p)) != prot) break;
                ++next;
            }
#endif
            if (mprotect((void *)pages[n], (next - n) * LAB_VM16_PAGE, prot)) abort();
            for (; n < next; ++n) {
                index = (pages[n] - (uintptr_t)vm->base) / LAB_VM16_PAGE;
                __atomic_fetch_and(&vm->dirty[index / 64], ~(UINT64_C(1) << (index % 64)), __ATOMIC_RELEASE);
            }
        }
    }
    return count;
}
int lab_vm16_free(LabNativeVm16 *vm) {
    if (!vm) return 1;
    if (munmap(vm->base, vm->bytes)) return 0;
    free(vm->dirty); free(vm->pages); free(vm); return 1;
}
