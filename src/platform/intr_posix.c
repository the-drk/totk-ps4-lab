// Original thread-interruption adapter: plat_intr_self/free/stop/resume from the pinned runtime's platform.h.
// Contract: docs/SCHEDULER-CONTRACT.md section 4 (I1-I6); tests: tests/intr_contract.c.
//
// Host build (Linux x86-64): a real-time signal whose handler records the interrupted rip and rsp, parks the
// thread until resumed, and optionally redirects it by rewriting the saved rip. Kit build (TOTK_LAB_PS4) and any
// other target: interruption is NOT implemented, plat_intr_self returns NULL (the contract's failure value)
// and the runtime then skips asynchronous preemption for that thread, as it does under TOTK_ASYNC_PREEMPT=2.
// Nothing is faked: the signal number, the Orbis ucontext layout and delivery latency are unverified (I6, R5).
#define _GNU_SOURCE
#include "platform.h"
#include <stdlib.h>

#if !defined(__linux__) || !defined(__x86_64__) || defined(TOTK_LAB_PS4)

PlatIntr *plat_intr_self(void) { return NULL; }
void plat_intr_free(PlatIntr *t) { (void)t; }
int plat_intr_stop(PlatIntr *t, uint64_t *rip, uint64_t *rsp) { (void)t, (void)rip, (void)rsp; return 0; }
int plat_intr_resume(PlatIntr *t, uint64_t to) { (void)t, (void)to; return 0; }

#else

#include "lab_intr.h"
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

enum { IDLE, REQUESTED, STOPPED, GO };   // the state machine of one handle

struct PlatIntr {
    pthread_t owner;
    uint32_t state;                 // atomic, a futex word
    uint32_t in_use;                // atomic: 1 while handed out
    uint64_t rip, rsp, redirect;    // written by the handler (rip, rsp) and by resume (redirect)
    struct PlatIntr *next_free;
};

// Handles are never returned to the OS: a late signal may still look at one. Recycled through a free list.
static PlatIntr *free_list;
static pthread_mutex_t list_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread PlatIntr *tl_handle;   // read by the signal handler
static pthread_once_t installed = PTHREAD_ONCE_INIT;
static int install_ok;

static long futex(uint32_t *word, int op, uint32_t val) { return syscall(SYS_futex, word, op, val, NULL, NULL, 0); }

static void handler(int sig, siginfo_t *info, void *ctx_) {
    (void)sig, (void)info;
    const int saved_errno = errno;
    PlatIntr *h = tl_handle;
    ucontext_t *ctx = ctx_;
    // Ignore a stale signal: no handle, handle of another thread, or no request outstanding (a stop that timed out).
    if (h && pthread_equal(h->owner, pthread_self()) && __atomic_load_n(&h->state, __ATOMIC_ACQUIRE) == REQUESTED) {
        h->rip = (uint64_t)ctx->uc_mcontext.gregs[REG_RIP];
        h->rsp = (uint64_t)ctx->uc_mcontext.gregs[REG_RSP];
        uint32_t expect = REQUESTED;
        if (__atomic_compare_exchange_n(&h->state, &expect, STOPPED, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            futex(&h->state, FUTEX_WAKE_PRIVATE, 1);   // the stopper may be waiting
            while (__atomic_load_n(&h->state, __ATOMIC_ACQUIRE) == STOPPED)
                futex(&h->state, FUTEX_WAIT_PRIVATE, STOPPED);
            if (h->redirect) ctx->uc_mcontext.gregs[REG_RIP] = (greg_t)h->redirect;
            __atomic_store_n(&h->state, IDLE, __ATOMIC_RELEASE);
            futex(&h->state, FUTEX_WAKE_PRIVATE, 1);
        }
    }
    errno = saved_errno;
}

static void install(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = handler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    install_ok = sigaction(LAB_INTR_SIGNAL, &sa, NULL) == 0;
}

PlatIntr *plat_intr_self(void) {
    pthread_once(&installed, install);
    if (!install_ok) return NULL;
    PlatIntr *h = NULL;
    pthread_mutex_lock(&list_lock);
    if (free_list) { h = free_list; free_list = h->next_free; }
    pthread_mutex_unlock(&list_lock);
    if (!h) h = malloc(sizeof *h);
    if (!h) return NULL;
    memset(h, 0, sizeof *h);
    h->owner = pthread_self();
    h->in_use = 1;
    tl_handle = h;
    return h;
}

void plat_intr_free(PlatIntr *h) {
    if (!h || !__atomic_exchange_n(&h->in_use, 0, __ATOMIC_ACQ_REL)) return;   // freeing twice is harmless
    // A handle that is stopped must not be recycled: let it go first (it continues where it stopped).
    if (__atomic_load_n(&h->state, __ATOMIC_ACQUIRE) == STOPPED) plat_intr_resume(h, 0);
    __atomic_store_n(&h->state, IDLE, __ATOMIC_RELEASE);
    h->owner = (pthread_t)0;   // a late signal sees a handle that is not its thread's and does nothing
    pthread_mutex_lock(&list_lock);
    h->next_free = free_list;
    free_list = h;
    pthread_mutex_unlock(&list_lock);
}

int plat_intr_stop(PlatIntr *h, uint64_t *rip, uint64_t *rsp) {
    if (!h || !__atomic_load_n(&h->in_use, __ATOMIC_ACQUIRE) || pthread_equal(h->owner, pthread_self())) return 0;
    uint32_t idle = IDLE;
    if (!__atomic_compare_exchange_n(&h->state, &idle, REQUESTED, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
    h->redirect = 0;
    if (pthread_kill(h->owner, LAB_INTR_SIGNAL) != 0) {
        uint32_t req = REQUESTED;
        __atomic_compare_exchange_n(&h->state, &req, IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        return 0;
    }
    const uint64_t deadline = plat_now_ns() + LAB_INTR_STOP_TIMEOUT_NS;
    while (__atomic_load_n(&h->state, __ATOMIC_ACQUIRE) != STOPPED) {
        if (plat_now_ns() >= deadline) {
            // Did not stop in time (blocked, or signal masked). Withdraw the request: a handler that runs later
            // sees IDLE and returns at once. If it won the race meanwhile, the thread IS stopped: carry on.
            uint32_t req = REQUESTED;
            if (__atomic_compare_exchange_n(&h->state, &req, IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
            break;
        }
        sched_yield();
    }
    if (rip) *rip = h->rip;
    if (rsp) *rsp = h->rsp;
    return 1;
}

int plat_intr_resume(PlatIntr *h, uint64_t to) {
    if (!h || __atomic_load_n(&h->state, __ATOMIC_ACQUIRE) != STOPPED) return 0;
    h->redirect = to;
    __atomic_store_n(&h->state, GO, __ATOMIC_RELEASE);
    futex(&h->state, FUTEX_WAKE_PRIVATE, 1);
    while (__atomic_load_n(&h->state, __ATOMIC_ACQUIRE) != IDLE) sched_yield();   // it has left the handler
    return 1;
}

#endif
