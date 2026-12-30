// Isolated cross-thread fiber migration contract suitable for ThreadSanitizer
// and ASan/UBSan without intentional signals or page faults.
#include "platform.h"
#include "fiber_fault.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static PlatFiber *fiber;
static _Thread_local PlatFiber *home;
__attribute__((noinline)) static PlatFiber *get_home(void) { return home; }

// Non-atomic payload handed off across threads exclusively through fiber switches
// and atomic completion publication: TSan checks the switch happens-before edge.
static uint64_t shared_payload;
static uint32_t seen[2];
static unsigned completed;
static unsigned turns;

extern int lab_fiber_check_registers(PlatFiber *to);
static uint16_t x87_get(void) {
    uint16_t value;
    __asm__ volatile("fnstcw %0" : "=m"(value));
    return value;
}
static void x87_set(uint16_t value) { __asm__ volatile("fldcw %0" : : "m"(value)); }

static void body(void *arg) {
    if (arg != &turns) abort();
    volatile uint64_t stack_guard = UINT64_C(0x123456789abcdef0);
    uint64_t local_counter = 0;
    plat_fp_set((plat_fp_get() & ~PLAT_FP_RC_MASK) | 0x6000u);
    x87_set((x87_get() & ~0x0c00u) | 0x0c00u);
    for (;;) {
        uint64_t expected = (uint64_t)turns * 3u + 1u;
        if (shared_payload != expected) abort();
        shared_payload = expected + 1u;
        ++local_counter;
        seen[turns & 1u] = plat_thread_id();
        ++turns;
        if (stack_guard != UINT64_C(0x123456789abcdef0)
            || local_counter != turns
            || (plat_fp_get() & PLAT_FP_RC_MASK) != 0x6000u
            || (x87_get() & 0x0c00u) != 0x0c00u) abort();
        if (!lab_fiber_check_registers(get_home())) abort();
    }
}

static void *worker(void *raw) {
    unsigned id = (unsigned)(uintptr_t)raw;
    home = plat_fiber_self();
    if (!home || plat_fiber_self()) abort();
    uint32_t saved_fp = plat_fp_get();
    uint16_t saved_x87 = x87_get();
    uint16_t rounding = id ? 0x0800u : 0x0400u;
    x87_set((saved_x87 & ~0x0c00u) | rounding);
    plat_fp_set((saved_fp & ~PLAT_FP_RC_MASK) | (id ? 0x4000u : 0x2000u));
    for (unsigned i = id; i < 2000; i += 2) {
        while (__atomic_load_n(&completed, __ATOMIC_ACQUIRE) != i) plat_yield();
        if (shared_payload != (uint64_t)i * 3u) abort();
        shared_payload = (uint64_t)i * 3u + 1u;
        if (!lab_fiber_check_registers(fiber)) abort();
        if (shared_payload != (uint64_t)i * 3u + 2u) abort();
        shared_payload = (uint64_t)(i + 1u) * 3u;
        if ((x87_get() & 0x0c00u) != rounding) abort();
        if ((plat_fp_get() & PLAT_FP_RC_MASK) != (id ? 0x4000u : 0x2000u)) abort();
        __atomic_store_n(&completed, i + 1, __ATOMIC_RELEASE);
    }
    plat_fp_set(saved_fp);
    x87_set(saved_x87);
    plat_fiber_unself();
    return NULL;
}

int main(void) {
    if (plat_fiber_new(1, body, NULL) || plat_fiber_new(65536, NULL, NULL)) abort();
    fiber = plat_fiber_new(65536, body, &turns);
    if (!fiber) abort();
    pthread_t threads[2];
    for (uintptr_t i = 0; i < 2; ++i)
        if (pthread_create(&threads[i], NULL, worker, (void *)i)) abort();
    for (unsigned i = 0; i < 2; ++i)
        if (pthread_join(threads[i], NULL)) abort();
    if (turns != 2000 || shared_payload != 6000u || !seen[0] || !seen[1] || seen[0] == seen[1]) abort();
    plat_fiber_free(fiber);
    puts("PASS TSan fiber migration: 2000 cross-thread switches, non-atomic handoff, GPR/stack/MXCSR/x87 preservation");
    return 0;
}
