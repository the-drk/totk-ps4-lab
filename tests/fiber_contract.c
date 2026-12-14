#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "platform.h"
#include "fiber_fault.h"
#include "native_vm16.h"
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <ucontext.h>
#include <stdio.h>
#include <stdlib.h>

static PlatFiber *fiber;
static _Thread_local PlatFiber *home;
__attribute__((noinline)) static PlatFiber *get_home(void) { return home; }
static unsigned turns, completed;
static uint32_t seen[2];
static PlatIntr *interrupts[2];
static unsigned ready, finish;
static unsigned growth_faults;
static LabNativeVm16 *guest;
static unsigned guest_faults;
static unsigned in_fiber, release_fiber;
static uintptr_t fiber_bottom, fiber_top;
static uint64_t fiber_progress;
static int stop_eventually(PlatIntr *target, uint64_t *rip, uint64_t *rsp) {
    uint64_t start = plat_now_ns();
    do {
        if (plat_intr_stop(target, rip, rsp)) return 1;
        plat_yield();
    } while (plat_now_ns() - start < UINT64_C(1000000000));
    return 0;
}
static void stack_fault(int signal, siginfo_t *info, void *raw) {
    ucontext_t *context = raw;
#if defined(__ORBIS__)
    int write = (context->uc_mcontext.mc_err & 2) != 0;
#else
    int write = (context->uc_mcontext.gregs[REG_ERR] & 2) != 0;
#endif
    if (signal == SIGSEGV && lab_vm16_write_fault(guest, (uintptr_t)info->si_addr, write)) {
        __atomic_add_fetch(&guest_faults, 1, __ATOMIC_RELAXED);
        return;
    }
    if (signal == SIGSEGV && lab_fiber_grow_fault((uintptr_t)info->si_addr)) {
        __atomic_add_fetch(&growth_faults, 1, __ATOMIC_RELAXED);
        return;
    }
    _Exit(91);
}
__attribute__((noinline)) static void consume_stack(unsigned depth) {
    volatile unsigned char frame[4096];
    for (size_t i = 0; i < sizeof(frame); ++i) frame[i] = (unsigned char)(depth + i);
    if (depth) consume_stack(depth - 1);
    for (size_t i = 0; i < sizeof(frame); ++i)
        if (frame[i] != (unsigned char)(depth + i)) abort();
}
extern int lab_fiber_check_registers(PlatFiber *to);
extern void lab_fiber_probe_growth(void);
static uint16_t x87_get(void) {
    uint16_t value;
    __asm__ volatile("fnstcw %0" : "=m"(value));
    return value;
}
static void x87_set(uint16_t value) { __asm__ volatile("fldcw %0" : : "m"(value)); }
static void body(void *arg) {
    if (arg != &turns) abort();
    volatile uint64_t stack_value = UINT64_C(0x123456789abcdef0);
    if (lab_fiber_committed_bytes() != 65536) abort();
    lab_fiber_probe_growth();
    consume_stack(31);
    if (lab_fiber_committed_bytes() <= 65536 || lab_fiber_committed_bytes() > 256 * 1024) abort();
    if (!lab_fiber_stack_bounds(&fiber_bottom, &fiber_top)) abort();
    __atomic_store_n(&in_fiber, 1, __ATOMIC_RELEASE);
    // Remain on the fiber stack until the controller has captured it. Native
    // owner registration alone does not prove that a stop interrupted a fiber.
    while (!__atomic_load_n(&release_fiber, __ATOMIC_ACQUIRE))
        __atomic_add_fetch(&fiber_progress, 1, __ATOMIC_RELAXED);
    plat_fp_set((plat_fp_get() & ~PLAT_FP_RC_MASK) | 0x6000u);
    x87_set((x87_get() & ~0x0c00u) | 0x0c00u);
    for (;;) {
        unsigned turn = __atomic_load_n(&turns, __ATOMIC_RELAXED);
        if (turn == 1) {
            __atomic_store_n(&in_fiber, 2, __ATOMIC_RELEASE);
            while (__atomic_load_n(&release_fiber, __ATOMIC_ACQUIRE) != 2)
                __atomic_add_fetch(&fiber_progress, 1, __ATOMIC_RELAXED);
        }
        seen[turn & 1] = plat_thread_id();
        volatile uint64_t *slot = (volatile uint64_t *)((unsigned char *)lab_vm16_base(guest)
            + (turn & 1) * LAB_VM16_PAGE);
        ++*slot;
        if (stack_value != UINT64_C(0x123456789abcdef0)
            || (plat_fp_get() & PLAT_FP_RC_MASK) != 0x6000u
            || (x87_get() & 0x0c00u) != 0x0c00u) abort();
        __atomic_add_fetch(&turns, 1, __ATOMIC_RELEASE);
        if (!lab_fiber_check_registers(get_home())) abort();
    }
}
static void *worker(void *raw) {
    unsigned id = (unsigned)(uintptr_t)raw;
    interrupts[id] = plat_intr_self();
    if (!interrupts[id]) abort();
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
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
    // Keep both native owners alive until the controller is done. Teardown and
    // stop/resume must never race; a completed fiber can still be suspended.
    while (!__atomic_load_n(&finish, __ATOMIC_ACQUIRE)) plat_yield();
    plat_fiber_unself();
    return NULL;
}
int main(void) {
    guest = lab_vm16_reserve(0, 2 * LAB_VM16_PAGE, 1);
    if (!guest || !lab_vm16_commit(guest, 0, 2 * LAB_VM16_PAGE)) abort();
    struct sigaction action, old;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = stack_fault;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    if (sigemptyset(&action.sa_mask) || sigaction(SIGSEGV, &action, &old)) abort();
    if (plat_fiber_new(1, body, NULL) || plat_fiber_new(65536, NULL, NULL)) abort();
    fiber = plat_fiber_new(256 * 1024, body, &turns);
    if (!fiber) abort();
    pthread_t threads[2];
    for (uintptr_t i = 0; i < 2; ++i) if (pthread_create(&threads[i], NULL, worker, (void *)i)) abort();
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != 2) plat_yield();
    for (unsigned id = 0; id < 2; ++id) {
        while (__atomic_load_n(&in_fiber, __ATOMIC_ACQUIRE) != id + 1) plat_yield();
        for (unsigned i = 0; i < 20; ++i) {
            uint64_t rip, rsp;
            if (!stop_eventually(interrupts[id], &rip, &rsp) || !rip
                || rsp < fiber_bottom || rsp >= fiber_top) abort();
            uint64_t before = __atomic_load_n(&fiber_progress, __ATOMIC_RELAXED);
            plat_sleep_ns(100000);
            if (__atomic_load_n(&fiber_progress, __ATOMIC_RELAXED) != before
                || !plat_intr_resume(interrupts[id], 0)) abort();
        }
        __atomic_store_n(&release_fiber, id + 1, __ATOMIC_RELEASE);
    }
    for (unsigned i = 0; i < 100; ++i) {
        for (unsigned id = 0; id < 2; ++id) {
            uint64_t rip, rsp;
            if (!stop_eventually(interrupts[id], &rip, &rsp) || !rip || !rsp
                || !plat_intr_resume(interrupts[id], 0)) abort();
        }
    }
    __atomic_store_n(&finish, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 2; ++i) if (pthread_join(threads[i], NULL)) abort();
    for (unsigned i = 0; i < 2; ++i) plat_intr_free(interrupts[i]);
    uintptr_t pages[2];
    if (lab_vm16_written(guest, 0, 2 * LAB_VM16_PAGE, pages, 2, 1) != 2) abort();
    for (unsigned i = 0; i < 2; ++i)
        if (*(uint64_t *)((unsigned char *)lab_vm16_base(guest) + i * LAB_VM16_PAGE) != 1000) abort();
    if (guest_faults != 2 || !lab_vm16_free(guest)) abort();
    guest = NULL;
    if (turns != 2000 || !seen[0] || !seen[1] || seen[0] == seen[1]) abort();
    plat_fiber_free(fiber);
    if (!growth_faults || sigaction(SIGSEGV, &old, NULL)) abort();
    puts("PASS experimental SysV fibers: 2000 cross-thread resumptions, all six callee-saved GPRs, preserved stack/MXCSR/x87 control, native TLS identity, 40 proven in-fiber captures across migration and 200 native-owner interruptions");
    return 0;
}
