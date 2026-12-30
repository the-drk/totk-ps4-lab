// Original SysV migratable contexts. Bounded reserved stacks grow in native
// chunks through a separately owned fault router, never through guest VM.
#include "platform.h"
#include "fiber_fault.h"
#include <stddef.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

struct PlatFiber {
    uint64_t registers[7];
    uint32_t mxcsr;
    uint16_t fpcw, padding;
    void *mapping;
    size_t mapped_bytes;
    void (*fn)(void *);
    void *arg;
    void *fake_stack;
    const void *bottom;
    size_t stack_bytes;
    size_t committed_bytes;
    int root;
    void *tsan_fiber;
};
_Static_assert(offsetof(PlatFiber, mxcsr) == 56, "assembly layout");
_Static_assert(offsetof(PlatFiber, fpcw) == 60, "assembly layout");
extern void lab_fiber_swap(PlatFiber *, PlatFiber *);
static _Thread_local PlatFiber *current, *root, *previous;
// A resumed fiber may be on a different thread. Never retain a TLS address
// across lab_fiber_swap; access these only through out-of-line calls.
__attribute__((noinline)) static PlatFiber *get_current(void) { return current; }
__attribute__((noinline)) static void set_current(PlatFiber *value) { current = value; }
__attribute__((noinline)) static PlatFiber *get_previous(void) { return previous; }
__attribute__((noinline)) static void set_previous(PlatFiber *value) { previous = value; }

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define LAB_ASAN_FIBERS 1
#endif
#if __has_feature(thread_sanitizer)
#define LAB_TSAN_FIBERS 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define LAB_ASAN_FIBERS 1
#endif
#if defined(__SANITIZE_THREAD__)
#define LAB_TSAN_FIBERS 1
#endif
#if defined(LAB_ASAN_FIBERS)
#include <sanitizer/common_interface_defs.h>
static void finish_switch(PlatFiber *self) {
    const void *old_bottom;
    size_t old_size;
    __sanitizer_finish_switch_fiber(self->fake_stack, &old_bottom, &old_size);
    PlatFiber *old = get_previous();
    if (old && old->root) { old->bottom = old_bottom; old->stack_bytes = old_size; }
}
#else
static void finish_switch(PlatFiber *self) { (void)self; (void)get_previous(); }
#endif
#if defined(LAB_TSAN_FIBERS)
#if defined(__has_include)
#if __has_include(<sanitizer/tsan_interface.h>)
#include <sanitizer/tsan_interface.h>
#define LAB_HAVE_TSAN_HEADER 1
#endif
#endif
#if !defined(LAB_HAVE_TSAN_HEADER)
extern void *__tsan_get_current_fiber(void);
extern void *__tsan_create_fiber(unsigned flags);
extern void __tsan_destroy_fiber(void *fiber);
extern void __tsan_switch_to_fiber(void *fiber, unsigned flags);
#endif
#endif

static _Noreturn void fiber_entry(void) {
    PlatFiber *self = get_current();
    finish_switch(self);
    self->fn(self->arg);
    abort(); // The public contract requires fn never to return.
}

PlatFiber *plat_fiber_self(void) {
    if (get_current()) return NULL;
    PlatFiber *self = calloc(1, sizeof(*self));
    if (!self) return NULL;
    self->root = 1;
#if defined(LAB_TSAN_FIBERS)
    self->tsan_fiber = __tsan_get_current_fiber();
#endif
    root = self;
    set_current(self);
    return self;
}
void plat_fiber_unself(void) {
    PlatFiber *self = get_current();
    if (!self || self != root || !self->root) abort();
    set_current(NULL);
    root = NULL;
    free(self);
}
PlatFiber *plat_fiber_new(size_t bytes, void (*fn)(void *), void *arg) {
    long native = sysconf(_SC_PAGESIZE);
    if (!fn || native <= 0) return NULL;
    size_t page = (size_t)native;
    if (page < 16384) page = 16384;
    // Pinned kernel.c requests a 256 MiB virtual range per fiber.
    // Keep the smaller console bound until sparse backing is measured.
#if defined(__linux__) && !defined(__ORBIS__)
    const size_t limit = 256u * 1024 * 1024;
#else
    const size_t limit = 64u * 1024 * 1024;
#endif
    if ((page & (page - 1)) || bytes < 65536 || bytes > limit
        || bytes > SIZE_MAX - (page - 1)) return NULL;
    bytes = (bytes + page - 1) & ~(page - 1);
    if (bytes > SIZE_MAX - 2 * page) return NULL;
    PlatFiber *self = calloc(1, sizeof(*self));
    if (!self) return NULL;
    self->mapped_bytes = bytes + 2 * page;
    self->mapping = mmap(NULL, self->mapped_bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (self->mapping == MAP_FAILED) { free(self); return NULL; }
    self->bottom = (unsigned char *)self->mapping + page;
    self->stack_bytes = bytes;
    self->committed_bytes = bytes < 65536 ? bytes : 65536;
    if (mprotect((unsigned char *)self->bottom + bytes - self->committed_bytes,
                 self->committed_bytes, PROT_READ | PROT_WRITE)) {
        if (munmap(self->mapping, self->mapped_bytes)) abort();
        free(self); return NULL;
    }
    // On entry after ret: RSP % 16 == 8, as required by the SysV ABI.
    uintptr_t top = ((uintptr_t)self->bottom + bytes) & ~(uintptr_t)15;
    uintptr_t *stack = (uintptr_t *)(top - 16);
    stack[0] = (uintptr_t)fiber_entry;
    stack[1] = 0;
    self->registers[0] = (uintptr_t)stack;
    __asm__ volatile("stmxcsr %0" : "=m"(self->mxcsr));
    __asm__ volatile("fnstcw %0" : "=m"(self->fpcw));
    self->fn = fn; self->arg = arg;
#if defined(LAB_TSAN_FIBERS)
    self->tsan_fiber = __tsan_create_fiber(0);
    if (!self->tsan_fiber) {
        if (munmap(self->mapping, self->mapped_bytes)) abort();
        free(self); return NULL;
    }
#endif
    return self;
}
int lab_fiber_grow_fault(uintptr_t address) {
    PlatFiber *self = get_current();
    if (!self || self->root || address < (uintptr_t)self->bottom
        || address - (uintptr_t)self->bottom >= self->stack_bytes) return 0;
    uintptr_t top = (uintptr_t)self->bottom + self->stack_bytes;
    uintptr_t accessible = top - self->committed_bytes;
    if (address >= accessible) return 0; // Not a missing stack page.
    // 64 KiB chunks are multiples of every admitted native page size. Commit
    // through the fault, including skipped chunks (large frames/stack probes).
    uintptr_t start = address & ~(uintptr_t)(65536 - 1);
    if (start < (uintptr_t)self->bottom) start = (uintptr_t)self->bottom;
    if (mprotect((void *)start, accessible - start, PROT_READ | PROT_WRITE)) return 0;
    self->committed_bytes = top - start;
    return 1;
}
size_t lab_fiber_committed_bytes(void) {
    PlatFiber *self = get_current();
    return self && !self->root ? self->committed_bytes : 0;
}
int lab_fiber_stack_bounds(uintptr_t *bottom, uintptr_t *top) {
    PlatFiber *self = get_current();
    if (!self || self->root || !bottom || !top) return 0;
    *bottom = (uintptr_t)self->bottom;
    *top = *bottom + self->stack_bytes;
    return 1;
}
void plat_fiber_switch(PlatFiber *to) {
    PlatFiber *from = get_current();
    if (!from || !to || from == to) abort();
#if defined(LAB_ASAN_FIBERS)
    // Root native-stack bounds are discovered on the first fiber arrival below.
    __sanitizer_start_switch_fiber(&from->fake_stack, to->bottom, to->stack_bytes);
#endif
    set_current(to);
    set_previous(from);
#if defined(LAB_TSAN_FIBERS)
    __tsan_switch_to_fiber(to->tsan_fiber, 0);
#endif
    lab_fiber_swap(from, to);
    finish_switch(from);
}
void plat_fiber_free(PlatFiber *self) {
    if (!self) return;
    // Caller must exclude all runners and retain roots on their owning threads.
    if (self == get_current() || self->root) abort();
#if defined(LAB_TSAN_FIBERS)
    if (self->tsan_fiber) __tsan_destroy_fiber(self->tsan_fiber);
#endif
    if (munmap(self->mapping, self->mapped_bytes)) abort();
    free(self);
}
