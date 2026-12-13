#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static PlatFiber *fiber;
static _Thread_local PlatFiber *home;
__attribute__((noinline)) static PlatFiber *get_home(void) { return home; }
static unsigned turns, completed;
static uint32_t seen[2];
extern int lab_fiber_check_registers(PlatFiber *to);
static uint16_t x87_get(void) {
    uint16_t value;
    __asm__ volatile("fnstcw %0" : "=m"(value));
    return value;
}
static void x87_set(uint16_t value) { __asm__ volatile("fldcw %0" : : "m"(value)); }
static void body(void *arg) {
    if (arg != &turns) abort();
    volatile uint64_t stack_value = UINT64_C(0x123456789abcdef0);
    plat_fp_set((plat_fp_get() & ~PLAT_FP_RC_MASK) | 0x6000u);
    x87_set((x87_get() & ~0x0c00u) | 0x0c00u);
    for (;;) {
        unsigned turn = __atomic_load_n(&turns, __ATOMIC_RELAXED);
        seen[turn & 1] = plat_thread_id();
        if (stack_value != UINT64_C(0x123456789abcdef0)
            || (plat_fp_get() & PLAT_FP_RC_MASK) != 0x6000u
            || (x87_get() & 0x0c00u) != 0x0c00u) abort();
        __atomic_add_fetch(&turns, 1, __ATOMIC_RELEASE);
        if (!lab_fiber_check_registers(get_home())) abort();
    }
}
static void *worker(void *raw) {
    unsigned id = (unsigned)(uintptr_t)raw;
    home = plat_fiber_self();
    if (!home || plat_fiber_self()) abort();
    uint32_t saved = plat_fp_get();
    uint16_t saved_x87 = x87_get();
    uint16_t rounding = id ? 0x0800u : 0x0400u;
    x87_set((saved_x87 & ~0x0c00u) | rounding);
    plat_fp_set((saved & ~PLAT_FP_RC_MASK) | (id ? 0x4000u : 0x2000u));
    for (unsigned i = id; i < 2000; i += 2) {
        while (__atomic_load_n(&completed, __ATOMIC_ACQUIRE) != i) plat_yield();
        if (!lab_fiber_check_registers(fiber)) abort();
        if ((x87_get() & 0x0c00u) != rounding) abort();
        if ((plat_fp_get() & PLAT_FP_RC_MASK) != (id ? 0x4000u : 0x2000u)) abort();
        // Publication after returning is essential: turns advances inside the
        // fiber, but the other worker must not enter until this switch is done.
        __atomic_store_n(&completed, i + 1, __ATOMIC_RELEASE);
    }
    plat_fp_set(saved);
    x87_set(saved_x87);
    plat_fiber_unself();
    return NULL;
}
int main(void) {
    if (plat_fiber_new(1, body, NULL) || plat_fiber_new(65536, NULL, NULL)) abort();
    fiber = plat_fiber_new(256 * 1024, body, &turns);
    if (!fiber) abort();
    pthread_t threads[2];
    for (uintptr_t i = 0; i < 2; ++i) if (pthread_create(&threads[i], NULL, worker, (void *)i)) abort();
    for (unsigned i = 0; i < 2; ++i) if (pthread_join(threads[i], NULL)) abort();
    if (turns != 2000 || !seen[0] || !seen[1] || seen[0] == seen[1]) abort();
    plat_fiber_free(fiber);
    puts("PASS experimental SysV fibers: 2000 cross-thread resumptions, all six callee-saved GPRs, preserved stack/MXCSR/x87 control, native TLS identity");
    return 0;
}
