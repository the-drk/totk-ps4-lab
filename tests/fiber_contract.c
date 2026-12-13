#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static PlatFiber *fiber;
static _Thread_local PlatFiber *home;
__attribute__((noinline)) static PlatFiber *get_home(void) { return home; }
static unsigned turns, completed;
static uint32_t seen[2];
static void body(void *arg) {
    if (arg != &turns) abort();
    volatile uint64_t stack_value = UINT64_C(0x123456789abcdef0);
    plat_fp_set((plat_fp_get() & ~PLAT_FP_RC_MASK) | 0x6000u);
    for (;;) {
        unsigned turn = __atomic_load_n(&turns, __ATOMIC_RELAXED);
        seen[turn & 1] = plat_thread_id();
        if (stack_value != UINT64_C(0x123456789abcdef0)
            || (plat_fp_get() & PLAT_FP_RC_MASK) != 0x6000u) abort();
        __atomic_add_fetch(&turns, 1, __ATOMIC_RELEASE);
        plat_fiber_switch(get_home());
    }
}
static void *worker(void *raw) {
    unsigned id = (unsigned)(uintptr_t)raw;
    home = plat_fiber_self();
    if (!home || plat_fiber_self()) abort();
    uint32_t saved = plat_fp_get();
    plat_fp_set((saved & ~PLAT_FP_RC_MASK) | (id ? 0x4000u : 0x2000u));
    for (unsigned i = id; i < 2000; i += 2) {
        while (__atomic_load_n(&completed, __ATOMIC_ACQUIRE) != i) plat_yield();
        plat_fiber_switch(fiber);
        if ((plat_fp_get() & PLAT_FP_RC_MASK) != (id ? 0x4000u : 0x2000u)) abort();
        // Publication after returning is essential: turns advances inside the
        // fiber, but the other worker must not enter until this switch is done.
        __atomic_store_n(&completed, i + 1, __ATOMIC_RELEASE);
    }
    plat_fp_set(saved);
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
    puts("PASS experimental SysV fibers: 2000 cross-thread resumptions, preserved stack and FP control, native TLS identity");
    return 0;
}
