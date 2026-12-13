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
#include <sys/mman.h>
#include <unistd.h>

enum { IDLE, PREPARING, REQUEST, CAPTURING, STOPPED, RESUMING, GO };
struct PlatIntr {
    pthread_t thread;
    int state, alive;
    uint64_t rip, rsp, target;
    stack_t old_stack;
    void *mapping;
    size_t mapped_bytes;
    int controller_set;
    pthread_t controller;
};
static _Thread_local PlatIntr *mine;
static pthread_mutex_t install_gate = PTHREAD_MUTEX_INITIALIZER;
static int installed;
static pthread_once_t key_once = PTHREAD_ONCE_INIT;
static pthread_key_t owner_key;
static void detach_owner(void *raw) {
    PlatIntr *self = raw;
    if (!self) return;
    if (__atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != IDLE) abort();
    // Only the owning native thread can restore its alternate stack. Clear the
    // handler's TLS pointer before releasing storage; a late cancelled signal
    // then has no handle to dereference. The process disposition remains owned.
    mine = NULL;
    if (sigaltstack(&self->old_stack, NULL)) abort();
    if (munmap(self->mapping, self->mapped_bytes)) abort();
    self->mapping = NULL;
    __atomic_store_n(&self->alive, 0, __ATOMIC_RELEASE);
}
static void make_key(void) {
    if (pthread_key_create(&owner_key, detach_owner)) abort();
}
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
    if (pthread_once(&key_once, make_key)) abort();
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
    long native = sysconf(_SC_PAGESIZE);
    if (native <= 0) { free(self); return NULL; }
    size_t page = (size_t)native;
    if (page < 16384) page = 16384;
    const size_t stack_bytes = 64 * 1024;
    if ((page & (page - 1)) || page > stack_bytes) { free(self); return NULL; }
    self->mapped_bytes = stack_bytes + 2 * page;
    self->mapping = mmap(NULL, self->mapped_bytes, PROT_NONE,
        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (self->mapping == MAP_FAILED) { free(self); return NULL; }
    stack_t alternate = {.ss_sp = (unsigned char *)self->mapping + page,
        .ss_size = stack_bytes, .ss_flags = 0};
    if (mprotect(alternate.ss_sp, stack_bytes, PROT_READ | PROT_WRITE)
        || sigaltstack(&alternate, &self->old_stack)) {
        if (munmap(self->mapping, self->mapped_bytes)) abort();
        free(self); return NULL;
    }
    if (pthread_setspecific(owner_key, self)) {
        if (sigaltstack(&self->old_stack, NULL)
            || munmap(self->mapping, self->mapped_bytes)) abort();
        free(self); return NULL;
    }
    self->thread = pthread_self();
    self->alive = 1;
    mine = self;
    return self;
}
void plat_intr_free(PlatIntr *self) {
    if (!self) return;
    // Caller must exclude stop/resume. External release is valid only after
    // joining: pthread exit detaches TLS and restores/releases the owned stack.
    if (__atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != IDLE) abort();
    if (mine == self) {
        if (pthread_setspecific(owner_key, NULL)) abort();
        detach_owner(self);
    } else if (__atomic_load_n(&self->alive, __ATOMIC_ACQUIRE)) abort();
    free(self);
}
int plat_intr_stop(PlatIntr *self, uint64_t *rip, uint64_t *rsp) {
    if (!self || !rip || !rsp || !__atomic_load_n(&self->alive, __ATOMIC_ACQUIRE)
        || pthread_equal(self->thread, pthread_self())) return 0;
    int expected = IDLE;
    if (!__atomic_compare_exchange_n(&self->state, &expected, PREPARING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
    // Single controlling native thread per handle. Bind only after exclusive
    // request acquisition, so competing callers cannot race controller fields.
    if (self->controller_set && !pthread_equal(self->controller, pthread_self())) {
        __atomic_store_n(&self->state, IDLE, __ATOMIC_RELEASE); return 0;
    }
    if (!self->controller_set) {
        self->controller = pthread_self(); self->controller_set = 1;
    }
    __atomic_store_n(&self->state, REQUEST, __ATOMIC_RELEASE);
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
    if (!self || __atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != STOPPED
        || !self->controller_set || !pthread_equal(self->controller, pthread_self())) return 0;
    int expected = STOPPED;
    if (!__atomic_compare_exchange_n(&self->state, &expected, RESUMING, 0,
            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
    self->target = target;
    __atomic_store_n(&self->state, GO, __ATOMIC_RELEASE);
    // No locks, allocation or target-owned resources may be used here.
    while (__atomic_load_n(&self->state, __ATOMIC_ACQUIRE) != IDLE) __asm__ volatile("pause");
    return 1;
}
