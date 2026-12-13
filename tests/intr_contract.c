#include "platform.h"
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>

static PlatIntr *handle;
static unsigned ready, blocked, unblock, ending;
static uint64_t progress;
static void *worker(void *unused) {
    (void)unused;
    handle = plat_intr_self();
    if (!handle || plat_intr_self()) abort();
    __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&ending, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&blocked, __ATOMIC_ACQUIRE)) {
            sigset_t signals;
            sigemptyset(&signals); sigaddset(&signals, SIGUSR2);
            if (pthread_sigmask(SIG_BLOCK, &signals, NULL)) abort();
            __atomic_store_n(&blocked, 2, __ATOMIC_RELEASE);
            while (!__atomic_load_n(&unblock, __ATOMIC_ACQUIRE)) plat_yield();
            if (pthread_sigmask(SIG_UNBLOCK, &signals, NULL)) abort();
            __atomic_store_n(&blocked, 0, __ATOMIC_RELEASE);
        }
        __atomic_add_fetch(&progress, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}
int main(void) {
    pthread_t thread;
    if (pthread_create(&thread, NULL, worker, NULL)) abort();
    while (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) plat_yield();
    uint64_t rip, rsp;
    for (unsigned i = 0; i < 100; ++i) {
        if (!plat_intr_stop(handle, &rip, &rsp) || !rip || !rsp) abort();
        uint64_t before = __atomic_load_n(&progress, __ATOMIC_RELAXED);
        plat_sleep_ns(100000);
        if (__atomic_load_n(&progress, __ATOMIC_RELAXED) != before) abort();
        if (plat_intr_stop(handle, &rip, &rsp) || !plat_intr_resume(handle, 0)
            || plat_intr_resume(handle, 0)) abort();
    }
    __atomic_store_n(&blocked, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&blocked, __ATOMIC_ACQUIRE) != 2) plat_yield();
    if (plat_intr_stop(handle, &rip, &rsp)) abort();
    __atomic_store_n(&unblock, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&blocked, __ATOMIC_ACQUIRE)) plat_yield();
    // Late delivery must not leave the target stopped after timeout cancellation.
    if (!plat_intr_stop(handle, &rip, &rsp) || !plat_intr_resume(handle, 0)) abort();
    __atomic_store_n(&ending, 1, __ATOMIC_RELEASE);
    if (pthread_join(thread, NULL)) abort();
    plat_intr_free(handle);
    puts("PASS experimental interruption: 100 stable stops/resumes, duplicate-operation rejection, blocked-signal timeout and late delivery; redirection untested");
    return 0;
}
