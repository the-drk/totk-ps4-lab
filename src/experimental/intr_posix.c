// Original isolated signal handshake candidate. Dedicated SIGUSR2 ownership is
// mandatory; not linked into the production backend or concurrent with probes.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "platform.h"
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <stddef.h>

enum { IDLE, REQUEST, CAPTURING, STOPPED, GO };
struct PlatIntr { pthread_t thread; int state; uint64_t rip, rsp, target; };
static _Thread_local PlatIntr *mine;
static pthread_mutex_t install_gate = PTHREAD_MUTEX_INITIALIZER;
static int installed;
_Static_assert(__atomic_always_lock_free(sizeof(int), 0), "handler atomics must be lock-free");
#if defined(__ORBIS__)
_Static_assert(offsetof(ucontext_t, uc_mcontext) == 0x40, "PS4 signal overlay");
_Static_assert(offsetof(ucontext_t, uc_mcontext.mc_rip) == 0xe0, "PS4 RIP overlay");
#endif
static void handler(int signal, siginfo_t *info, void *raw) {
    (void)signal; (void)info;
    PlatIntr *self = mine;
    if (!self) return;
    // Claim the request before touching its payload. Otherwise a timeout may
    // cancel REQUEST and publish a new one while this handler still writes the
    // old capture, racing the next controller's reads.
    int expected = REQUEST;
    if (!__atomic_compare_exchange_n(&self->state, &expected, CAPTURING, 0,
            __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    ucontext_t *context = raw;
#if defined(__ORBIS__)
    self->rip = context->uc_mcontext.mc_rip;
    self->rsp = context->uc_mcontext.mc_rsp;
#else
    self->rip = context->uc_mcontext.gregs[REG_RIP];
    self->rsp = context->uc_mcontext.gregs[REG_RSP];
#endif
    __atomic_store_n(&self->state, STOPPED, __ATOMIC_RELEASE);
    while (__atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != GO) __asm__ volatile("pause");
    if (self->target) {
#if defined(__ORBIS__)
        context->uc_mcontext.mc_rip = self->target;
#else
        context->uc_mcontext.gregs[REG_RIP] = self->target;
#endif
    }
    __atomic_store_n(&self->state, IDLE, __ATOMIC_RELEASE);
}
PlatIntr *plat_intr_self(void) {
    if (mine) return NULL;
    if (pthread_mutex_lock(&install_gate)) abort();
    if (!installed) {
        struct sigaction old, action;
        memset(&action, 0, sizeof(action));
        action.sa_sigaction = handler;
        action.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        if (!sigaction(SIGUSR2, NULL, &old) && old.sa_handler == SIG_DFL
            && !sigaction(SIGUSR2, &action, NULL)) installed = 1;
    }
    if (pthread_mutex_unlock(&install_gate)) abort();
    if (!installed) return NULL;
    PlatIntr *self = calloc(1, sizeof(*self));
    if (!self) return NULL;
    self->thread = pthread_self();
    mine = self;
    return self;
}
void plat_intr_free(PlatIntr *self) {
    if (!self) return;
    // Caller must exclude stop/resume and either own this thread or have joined
    // it. Timeout alone never authorizes destruction of a running target.
    if (__atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != IDLE) abort();
    if (mine == self) mine = NULL;
    free(self);
}
int plat_intr_stop(PlatIntr *self, uint64_t *rip, uint64_t *rsp) {
    if (!self || !rip || !rsp || pthread_equal(self->thread, pthread_self())) return 0;
    int expected = IDLE;
    if (!__atomic_compare_exchange_n(&self->state, &expected, REQUEST, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
    if (pthread_kill(self->thread, SIGUSR2)) {
        __atomic_store_n(&self->state, IDLE, __ATOMIC_RELEASE); return 0;
    }
    uint64_t start = plat_now_ns();
    for (;;) {
        if (__atomic_load_n(&self->state, __ATOMIC_ACQUIRE) == STOPPED) {
            *rip = self->rip; *rsp = self->rsp; return 1;
        }
        if (plat_now_ns() - start >= 10000000u) {
            expected = REQUEST;
            if (__atomic_compare_exchange_n(&self->state, &expected, IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
        }
        __asm__ volatile("pause");
    }
}
int plat_intr_resume(PlatIntr *self, uint64_t target) {
    if (!self || __atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != STOPPED) return 0;
    self->target = target;
    __atomic_store_n(&self->state, GO, __ATOMIC_RELEASE);
    // No locks, allocation or target-owned resources may be used here.
    while (__atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != IDLE) __asm__ volatile("pause");
    return 1;
}
