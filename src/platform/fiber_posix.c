// Original fiber adapter for the fiber section of the pinned runtime's platform.h.
// Written from that header's contract and docs/SCHEDULER-CONTRACT.md, not copied from
// any backend. System V x86-64 only (Linux host and Orbis share this ABI).
//
// A fiber is a saved stack pointer. A switch pushes the callee-saved registers plus the
// MXCSR and x87 control word on the running stack, stores the stack pointer in the
// outgoing fiber, loads the incoming one and pops. No signal mask or system call is involved.
//
// Misuse that would corrupt memory (switching without plat_fiber_self, to the running
// fiber, freeing the running fiber or a thread's own context, a fiber function that
// returns) prints a diagnostic and aborts. It never returns a fabricated success.
#include "platform.h"
#include "lab_fiber.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#if !defined(__x86_64__)
#error "fiber_posix.c implements the System V x86-64 context switch only"
#endif

#ifndef __has_feature
#define __has_feature(x) 0
#endif
#if __has_feature(address_sanitizer) || defined(__SANITIZE_ADDRESS__)
#define LAB_FIBER_ASAN 1
void __sanitizer_start_switch_fiber(void **fake_stack_save, const void *bottom, size_t size);
void __sanitizer_finish_switch_fiber(void *fake_stack_save, const void **bottom_old, size_t *size_old);
void __asan_unpoison_memory_region(void const volatile *address, size_t size);
#endif
#if __has_feature(thread_sanitizer) || defined(__SANITIZE_THREAD__)
#define LAB_FIBER_TSAN 1
void *__tsan_get_current_fiber(void);
void *__tsan_create_fiber(unsigned flags);
void __tsan_destroy_fiber(void *fiber);
void __tsan_switch_to_fiber(void *fiber, unsigned flags);
#endif

struct PlatFiber {
    void *sp;            // saved stack pointer while the fiber is not running
    void *map;           // mapping base; NULL marks a thread's own context
    size_t map_bytes;
    size_t guard_bytes;
    void (*fn)(void *);
    void *arg;
#ifdef LAB_FIBER_ASAN
    const void *asan_lo; // usable stack bounds, handed to the sanitizer on every switch
    size_t asan_bytes;
    void *asan_fake;
#endif
#ifdef LAB_FIBER_TSAN
    void *tsan;
#endif
};

static size_t live_fibers, reserved_bytes;

static void fatal(const char *message) {
    fprintf(stderr, "fiber adapter: %s\n", message);
    fflush(stderr);
    abort();
}

// Thread-local state is reached only through these functions. A fiber can resume on a
// different thread than it left, so no compiler-cached thread-local address may live
// across a switch; every read after a switch goes through a fresh call.
static __thread PlatFiber *tl_current;   // the context running on this thread
static __thread PlatFiber tl_own;        // this thread's own context
static __thread PlatFiber *tl_leaving;   // set before a switch, taken by the code that starts running

static __attribute__((noinline)) PlatFiber *current_get(void) { return tl_current; }
static __attribute__((noinline)) void current_set(PlatFiber *f) { tl_current = f; }
static __attribute__((noinline)) PlatFiber *own_get(void) { return &tl_own; }
static __attribute__((noinline)) void leaving_set(PlatFiber *f) { tl_leaving = f; }
static __attribute__((noinline)) PlatFiber *leaving_take(void) {
    PlatFiber *f = tl_leaving;
    tl_leaving = NULL;
    return f;
}

size_t lab_fiber_granule(void) {
    long native = sysconf(_SC_PAGESIZE);
    size_t granule = native > 0 ? (size_t)native : 4096;
    return granule < 16384 ? 16384 : granule;
}

// lab_fiber_swap(void **save_sp, void *load_sp). Layout of the frame it leaves, low to high:
// x87 control word, MXCSR, r15, r14, r13, r12, rbx, rbp, return address.
void lab_fiber_swap(void **save_sp, void *load_sp);
void lab_fiber_boot(void);
__asm__(".pushsection .text\n"
        ".p2align 4\n"
        ".globl lab_fiber_swap\n"
        ".hidden lab_fiber_swap\n"
        ".type lab_fiber_swap, @function\n"
        "lab_fiber_swap:\n"
        "    pushq %rbp\n"
        "    pushq %rbx\n"
        "    pushq %r12\n"
        "    pushq %r13\n"
        "    pushq %r14\n"
        "    pushq %r15\n"
        "    subq $16, %rsp\n"
        "    fnstcw (%rsp)\n"
        "    stmxcsr 8(%rsp)\n"
        "    movq %rsp, (%rdi)\n"
        "    movq %rsi, %rsp\n"
        "    fldcw (%rsp)\n"
        "    ldmxcsr 8(%rsp)\n"
        "    addq $16, %rsp\n"
        "    popq %r15\n"
        "    popq %r14\n"
        "    popq %r13\n"
        "    popq %r12\n"
        "    popq %rbx\n"
        "    popq %rbp\n"
        "    ret\n"
        ".size lab_fiber_swap, .-lab_fiber_swap\n"
        // First entry: the ret above arrives with rsp = top - 8 as at a function entry. Align,
        // call fn-wrapper(r13) through r12 so the callee sees rsp = 8 mod 16, and trap if it returns.
        ".p2align 4\n"
        ".globl lab_fiber_boot\n"
        ".hidden lab_fiber_boot\n"
        ".type lab_fiber_boot, @function\n"
        "lab_fiber_boot:\n"
        "    .cfi_startproc\n"
        "    .cfi_undefined rip\n"
        "    andq $-16, %rsp\n"
        "    movq %r13, %rdi\n"
        "    callq *%r12\n"
        "    ud2\n"
        "    .cfi_endproc\n"
        ".size lab_fiber_boot, .-lab_fiber_boot\n"
        ".popsection\n");

// Runs on the new fiber's own stack at first entry.
static void fiber_start(PlatFiber *self) {
    PlatFiber *previous = leaving_take();
#ifdef LAB_FIBER_ASAN
    const void *bottom = NULL;
    size_t size = 0;
    __sanitizer_finish_switch_fiber(NULL, &bottom, &size);
    if (previous && !previous->map) previous->asan_lo = bottom, previous->asan_bytes = size;
#else
    (void)previous;
#endif
    self->fn(self->arg);
    fatal("a fiber function returned; fibers must switch away and never return");
}

PlatFiber *plat_fiber_self(void) {
    PlatFiber *own = own_get();
    PlatFiber *running = current_get();
    if (running == own) return own;   // already this thread's fiber, on its own context
    if (running) fatal("plat_fiber_self called while a fiber runs on this thread");
    *own = (PlatFiber){0};
#ifdef LAB_FIBER_TSAN
    own->tsan = __tsan_get_current_fiber();
#endif
    current_set(own);
    return own;
}

void plat_fiber_unself(void) {
    PlatFiber *running = current_get();
    if (!running) return;
    if (running != own_get()) fatal("plat_fiber_unself called while running on a fiber");
    current_set(NULL);
}

PlatFiber *plat_fiber_new(size_t stack, void (*fn)(void *arg), void *arg) {
    if (!fn || !stack) return NULL;
    const size_t granule = lab_fiber_granule();
    if (stack > SIZE_MAX - (granule - 1)) return NULL;
    const size_t bytes = (stack + granule - 1) / granule * granule;
    if (bytes < 2 * granule) return NULL;   // one guard granule plus at least one usable granule
    PlatFiber *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#ifdef MAP_NORESERVE
    flags |= MAP_NORESERVE;   // reserved, not committed
#endif
#ifdef MAP_STACK
    flags |= MAP_STACK;
#endif
    void *map = mmap(NULL, bytes, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (map == MAP_FAILED) {
        free(f);
        return NULL;
    }
    // Overflow must fault rather than corrupt a neighbour, so a guard that cannot be made fails creation.
    if (mprotect(map, granule, PROT_NONE) != 0) {
        munmap(map, bytes);
        free(f);
        return NULL;
    }
    f->map = map, f->map_bytes = bytes, f->guard_bytes = granule;
    f->fn = fn, f->arg = arg;
    uint64_t *top = (uint64_t *)((uintptr_t)map + bytes);   // granule-aligned, hence 16-aligned
    uint64_t *sp = top - 10;
    sp[0] = 0x037f;   // x87 control word: default (new fibers do not inherit the creator's)
    sp[1] = 0x1f80;   // MXCSR: default
    sp[2] = sp[3] = 0;                          // r15, r14
    sp[4] = (uint64_t)(uintptr_t)f;             // r13: argument of fiber_start
    sp[5] = (uint64_t)(uintptr_t)fiber_start;   // r12
    sp[6] = sp[7] = 0;                          // rbx, rbp
    sp[8] = (uint64_t)(uintptr_t)lab_fiber_boot;
    sp[9] = 0;
    f->sp = sp;
#ifdef LAB_FIBER_ASAN
    f->asan_lo = (const char *)map + granule;
    f->asan_bytes = bytes - granule;
#endif
#ifdef LAB_FIBER_TSAN
    f->tsan = __tsan_create_fiber(0);
#endif
    __atomic_add_fetch(&live_fibers, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&reserved_bytes, bytes, __ATOMIC_RELAXED);
    return f;
}

void plat_fiber_switch(PlatFiber *to) {
    PlatFiber *from = current_get();
    if (!from) fatal("plat_fiber_switch on a thread that is not a fiber (call plat_fiber_self first)");
    if (!to) fatal("plat_fiber_switch to NULL");
    if (to == from) fatal("plat_fiber_switch to the fiber that is already running");
    current_set(to);
    leaving_set(from);
#ifdef LAB_FIBER_TSAN
    __tsan_switch_to_fiber(to->tsan, 0);
#endif
#ifdef LAB_FIBER_ASAN
    __sanitizer_start_switch_fiber(&from->asan_fake, to->asan_lo, to->asan_bytes);
#endif
    lab_fiber_swap(&from->sp, to->sp);
    // Resumed, possibly on another thread. `from` is this frame's own fiber and stays valid.
    PlatFiber *previous = leaving_take();
#ifdef LAB_FIBER_ASAN
    const void *bottom = NULL;
    size_t size = 0;
    __sanitizer_finish_switch_fiber(from->asan_fake, &bottom, &size);
    if (previous && !previous->map) previous->asan_lo = bottom, previous->asan_bytes = size;
#else
    (void)previous;
#endif
}

void plat_fiber_free(PlatFiber *f) {
    if (!f) return;
    if (!f->map) fatal("plat_fiber_free on a thread's own context; use plat_fiber_unself");
    if (f == current_get()) fatal("plat_fiber_free on the running fiber");
#ifdef LAB_FIBER_ASAN
    __asan_unpoison_memory_region(f->map, f->map_bytes);   // frames abandoned mid-run leave stale poison
#endif
    if (munmap(f->map, f->map_bytes) != 0) {
        // Keep ownership: reusing or freeing memory the OS still maps would be worse than a leak.
        fprintf(stderr, "fiber adapter: munmap failed; leaking one fiber stack\n");
        return;
    }
#ifdef LAB_FIBER_TSAN
    __tsan_destroy_fiber(f->tsan);
#endif
    __atomic_sub_fetch(&live_fibers, 1, __ATOMIC_RELAXED);
    __atomic_sub_fetch(&reserved_bytes, f->map_bytes, __ATOMIC_RELAXED);
    free(f);
}

int lab_fiber_stack_info(const PlatFiber *fiber, void **base, size_t *bytes, size_t *guard_bytes) {
    if (!fiber || !fiber->map) return 0;
    if (base) *base = fiber->map;
    if (bytes) *bytes = fiber->map_bytes;
    if (guard_bytes) *guard_bytes = fiber->guard_bytes;
    return 1;
}

size_t lab_fiber_live_count(void) { return __atomic_load_n(&live_fibers, __ATOMIC_RELAXED); }
size_t lab_fiber_reserved_bytes(void) { return __atomic_load_n(&reserved_bytes, __ATOMIC_RELAXED); }
