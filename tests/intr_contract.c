#include "platform.h"
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static _Noreturn void failed(int line) {
    fprintf(stderr, "interruption contract failed at line %d\n", line);
    abort();
}
#define abort() failed(__LINE__)
static int stop_eventually(PlatIntr *target, uint64_t *rip, uint64_t *rsp) {
    // stop explicitly permits timeout on an unscheduled target. Distinguish
    // that from a broken handshake; bounded retries do not alter backend timeouts.
    uint64_t start = plat_now_ns();
    do {
        if (plat_intr_stop(target, rip, rsp)) return 1;
        plat_yield();
    } while (plat_now_ns() - start < UINT64_C(1000000000));
    return 0;
}

static PlatIntr *handle;
static unsigned ready, blocked, unblock, ending;
static uint64_t progress;
static unsigned redirect_ready;
extern void lab_intr_redirect_wait(unsigned *ready);
extern void lab_intr_redirect_return(void);
static void foreign_handler(int signal) { (void)signal; }
static void *foreign_controller(void *unused) {
    (void)unused;
    uint64_t rip, rsp;
    if (plat_intr_resume(handle, 0) || plat_intr_stop(handle, &rip, &rsp)) abort();
    return NULL;
}
static void *redirect_worker(void *unused) {
    (void)unused;
    handle = plat_intr_self();
    if (!handle) abort();
    // The assembly store is a release publication on x86-64. The compiler
    // cannot move handle initialization through this external call.
    lab_intr_redirect_wait(&redirect_ready);
    return NULL;
}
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
    // Refuse another subsystem's signal without replacing its disposition.
    struct sigaction foreign, original, observed;
    memset(&foreign, 0, sizeof(foreign));
    foreign.sa_handler = foreign_handler;
    if (sigemptyset(&foreign.sa_mask) || sigaction(SIGUSR2, &foreign, &original)) abort();
    if (plat_intr_self() || sigaction(SIGUSR2, NULL, &observed)
        || observed.sa_handler != foreign_handler) abort();
    if (sigaction(SIGUSR2, &original, NULL)) abort();
    if (plat_intr_stop(NULL, NULL, NULL) || plat_intr_resume(NULL, 0)) abort();
    pthread_t thread;
    if (pthread_create(&thread, NULL, worker, NULL)) abort();
    while (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) plat_yield();
    uint64_t rip, rsp;
    for (unsigned i = 0; i < 100; ++i) {
        if (!stop_eventually(handle, &rip, &rsp) || !rip || !rsp) abort();
        uint64_t before = __atomic_load_n(&progress, __ATOMIC_RELAXED);
        if (i == 0) {
            pthread_t other;
            if (pthread_create(&other, NULL, foreign_controller, NULL) || pthread_join(other, NULL)) abort();
        }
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
    if (!stop_eventually(handle, &rip, &rsp) || !plat_intr_resume(handle, 0)) abort();
    __atomic_store_n(&ending, 1, __ATOMIC_RELEASE);
    if (pthread_join(thread, NULL)) abort();
    plat_intr_free(handle);
    if (pthread_create(&thread, NULL, redirect_worker, NULL)) abort();
    while (!__atomic_load_n(&redirect_ready, __ATOMIC_ACQUIRE)) plat_yield();
    if (!stop_eventually(handle, &rip, &rsp)
        || !plat_intr_resume(handle, (uint64_t)(uintptr_t)lab_intr_redirect_return)) abort();
    if (pthread_join(thread, NULL)) abort();
    plat_intr_free(handle);
    // Self-release restores exactly the prior alternate stack, including an
    // existing application's stack, and allows registration again.
    stack_t previous, current;
    unsigned char *prior_memory = malloc(64 * 1024);
    if (!prior_memory) abort();
    stack_t prior = {.ss_sp = prior_memory, .ss_size = 64 * 1024, .ss_flags = 0};
    if (sigaltstack(&prior, &previous)) abort();
    PlatIntr *own = plat_intr_self();
    if (!own || sigaltstack(NULL, &current) || current.ss_sp == prior.ss_sp
        || current.ss_size < 64 * 1024 || (current.ss_flags & SS_DISABLE)) abort();
    if (plat_intr_stop(own, &rip, &rsp)) abort();
    plat_intr_free(own);
    if (sigaltstack(NULL, &current) || current.ss_sp != prior.ss_sp
        || current.ss_size != prior.ss_size || current.ss_flags != prior.ss_flags) abort();
    own = plat_intr_self();
    if (!own) abort();
    plat_intr_free(own);
    if (sigaltstack(&previous, NULL)) abort();
    free(prior_memory);
    puts("PASS experimental interruption: 100 stable stops/resumes, foreign-signal refusal, duplicate-operation rejection, blocked-signal timeout, late delivery and controlled RIP redirection");
    return 0;
}
