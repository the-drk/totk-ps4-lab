// Contract tests for the interruption adapter (src/platform/intr_posix.c). On a kit build the adapter reports
// "no interruption" (plat_intr_self returns NULL); this test then checks only that and passes.
#define _GNU_SOURCE
#include "platform.h"
#include "lab_intr.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#if defined(__linux__) && defined(__x86_64__) && !defined(TOTK_LAB_PS4)

// A redirect target that touches no stack: it records that it ran, waits to be released, then ends only this thread.
volatile int lab_landed, lab_release;
extern void lab_landing(void);
__asm__(".pushsection .text\n"
        ".globl lab_landing\n"
        ".type lab_landing,@function\n"
        "lab_landing:\n"
        "  movl $1, lab_landed(%rip)\n"
        "1: pause\n"
        "  cmpl $0, lab_release(%rip)\n"
        "  je 1b\n"
        "  movl $60, %eax\n"      // SYS_exit: ends the calling thread
        "  xorl %edi, %edi\n"
        "  syscall\n"
        ".size lab_landing,.-lab_landing\n"
        ".popsection\n");

typedef struct {
    PlatIntr *h;
    volatile uint64_t counter;
    volatile uint64_t stack_probe;   // an address on the worker's stack
    volatile int ready, quit, block_signal;
} Worker;

static void *worker_main(void *arg) {
    Worker *w = arg;
    w->stack_probe = (uint64_t)(uintptr_t)__builtin_frame_address(0);   // not &local: ASan may move locals off the stack
    w->h = plat_intr_self();
    w->ready = 1;
    while (!w->quit) {
        w->counter++;
        if (w->block_signal) {
            sigset_t set;
            sigemptyset(&set);
            sigaddset(&set, LAB_INTR_SIGNAL);
            pthread_sigmask(w->block_signal > 0 ? SIG_BLOCK : SIG_UNBLOCK, &set, NULL);
            w->block_signal = 0;
        }
    }
    plat_intr_free(w->h);
    return NULL;
}

static void start(Worker *w, pthread_t *t) {
    memset(w, 0, sizeof *w);
    pthread_create(t, NULL, worker_main, w);
    while (!w->ready) sched_yield();
}

static int stop_retrying(PlatIntr *h, uint64_t *rip, uint64_t *rsp) {   // a stop may legitimately time out under load
    for (int i = 0; i < 200; ++i)
        if (plat_intr_stop(h, rip, rsp)) return 1;
    return 0;
}

static void test_stop_resume(void) {
    Worker w;
    pthread_t t;
    start(&w, &t);
    CHECK(w.h != NULL);
    uint64_t rip = 0, rsp = 0;
    CHECK(stop_retrying(w.h, &rip, &rsp));
    CHECK(rip != 0 && rsp != 0);
    const uint64_t d = rsp > w.stack_probe ? rsp - w.stack_probe : w.stack_probe - rsp;
    CHECK(d < 65536);   // the stack pointer is on the worker's own stack
    const uint64_t frozen = w.counter;
    plat_sleep_ms(20);
    CHECK(w.counter == frozen);   // really stopped
    CHECK(plat_intr_stop(w.h, &rip, &rsp) == 0);   // already stopped
    CHECK(plat_intr_resume(w.h, 0) == 1);
    CHECK(plat_intr_resume(w.h, 0) == 0);          // not stopped any more
    const uint64_t before = w.counter;
    for (int k = 0; k < 500 && w.counter == before; ++k) plat_sleep_ms(1);
    CHECK(w.counter > before);                     // runs on where it stopped
    w.quit = 1;
    pthread_join(t, NULL);
}

static void test_repeat_and_many(void) {
    enum { N = 2 };   // no more spinning workers than a small CI host has CPUs
    Worker w[N];
    pthread_t t[N];
    for (int i = 0; i < N; ++i) start(&w[i], &t[i]);
    int stops = 0;
    for (int round = 0; round < 200; ++round)
        for (int i = 0; i < N; ++i) {
            uint64_t rip, rsp;
            if (plat_intr_stop(w[i].h, &rip, &rsp)) { ++stops; CHECK(plat_intr_resume(w[i].h, 0)); }
        }
    CHECK(stops > 0);
    for (int i = 0; i < N; ++i) {
        const uint64_t c = w[i].counter;
        for (int k = 0; k < 500 && w[i].counter == c; ++k) plat_sleep_ms(1);   // a loaded host may deschedule it
        CHECK(w[i].counter > c);   // nobody is left stopped
        w[i].quit = 1;
        pthread_join(t[i], NULL);
    }
}

static void test_timeout_withdraws_request(void) {
    Worker w;
    pthread_t t;
    start(&w, &t);
    w.block_signal = 1;   // the worker blocks the signal: it can never run the handler
    while (w.block_signal) sched_yield();
    uint64_t rip = 0, rsp = 0;
    const uint64_t t0 = plat_now_ns();
    CHECK(plat_intr_stop(w.h, &rip, &rsp) == 0);   // times out, the target is untouched
    CHECK(plat_now_ns() - t0 < UINT64_C(500000000));
    const uint64_t c = w.counter;
    for (int k = 0; k < 500 && w.counter == c; ++k) plat_sleep_ms(1);
    CHECK(w.counter > c);
    w.block_signal = -1;   // unblock: the stale signal arrives and must do nothing
    while (w.block_signal) sched_yield();
    plat_sleep_ms(10);
    const uint64_t c2 = w.counter;
    for (int k = 0; k < 500 && w.counter == c2; ++k) plat_sleep_ms(1);
    CHECK(w.counter > c2);                          // not left parked by the stale signal
    CHECK(stop_retrying(w.h, &rip, &rsp));          // and a fresh stop still works
    CHECK(plat_intr_resume(w.h, 0));
    w.quit = 1;
    pthread_join(t, NULL);
}

static void test_redirect(void) {
    Worker w;
    pthread_t t;
    start(&w, &t);
    uint64_t rip, rsp;
    CHECK(stop_retrying(w.h, &rip, &rsp));
    CHECK(plat_intr_resume(w.h, (uint64_t)(uintptr_t)lab_landing));
    for (int i = 0; i < 1000 && !lab_landed; ++i) plat_sleep_ms(1);
    CHECK(lab_landed == 1);                         // execution continued at the target, not where it stopped
    const uint64_t c = w.counter;
    plat_sleep_ms(10);
    CHECK(w.counter == c);                          // and the old loop is no longer running
    lab_release = 1;                                // the landing code ends the thread
    pthread_join(t, NULL);
    plat_intr_free(w.h);                            // the ended thread could not free its own handle
}

static void test_misuse(void) {
    uint64_t rip, rsp;
    CHECK(plat_intr_stop(NULL, &rip, &rsp) == 0);
    CHECK(plat_intr_resume(NULL, 0) == 0);
    plat_intr_free(NULL);
    PlatIntr *me = plat_intr_self();
    CHECK(me != NULL);
    CHECK(plat_intr_stop(me, &rip, &rsp) == 0);     // a thread cannot stop itself
    CHECK(plat_intr_resume(me, 0) == 0);
    plat_intr_free(me);
    plat_intr_free(me);                             // twice is harmless
    CHECK(plat_intr_stop(me, &rip, &rsp) == 0);     // a freed handle is not a target
}

int main(void) {
    test_misuse();
    test_stop_resume();
    test_repeat_and_many();
    test_timeout_withdraws_request();
    test_redirect();
    printf("%s interruption: stop/resume, redirect, timeout, repeated use; failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}

#else

int main(void) {
    uint64_t rip, rsp;
    CHECK(plat_intr_self() == NULL);   // no interruption here: the runtime must skip asynchronous preemption
    CHECK(plat_intr_stop(NULL, &rip, &rsp) == 0 && plat_intr_resume(NULL, 0) == 0);
    plat_intr_free(NULL);
    printf("%s interruption: not implemented on this target (reports no handle); failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}

#endif
