// Native recursive semantics, publication races and exclusion, no thread-ID guesses.
#include "platform.h"
#include <stdio.h>

static PlatRMutex mutex = PLAT_RMUTEX_INIT;
static PlatEvent started, proceed;
static volatile int32_t failures;
static uint64_t counter;
static void contender(void *raw) {
    (void)raw;
    if (plat_rmutex_trylock(&mutex)) { plat_inc32(&failures); plat_rmutex_unlock(&mutex); }
    plat_event_set(&started);
    plat_event_wait(&proceed);
    if (plat_rmutex_trylock(&mutex)) { plat_inc32(&failures); plat_rmutex_unlock(&mutex); }
    plat_event_set(&started);
    plat_rmutex_lock(&mutex);
    ++counter;
    plat_rmutex_unlock(&mutex);
}
static void recurse(unsigned depth) {
    plat_rmutex_lock(&mutex);
    if (!plat_rmutex_trylock(&mutex)) plat_inc32(&failures);
    else plat_rmutex_unlock(&mutex);
    if (depth) recurse(depth - 1);
    else ++counter;
    plat_rmutex_unlock(&mutex);
}
static void stress(void *raw) {
    (void)raw;
    for (unsigned i = 0; i < 1000; ++i) recurse(7);
}
enum { LOCKS = 32, THREADS = 8 };
static PlatRMutex lazy[LOCKS];
static uint64_t counts[LOCKS];
static PlatEvent launch;
static void lazy_worker(void *raw) {
    (void)raw;
    plat_event_wait(&launch);
    for (unsigned repeat = 0; repeat < 100; ++repeat) {
        for (unsigned i = 0; i < LOCKS; ++i) {
            plat_rmutex_lock(&lazy[i]);
            plat_rmutex_lock(&lazy[i]);
            ++counts[i];
            plat_rmutex_unlock(&lazy[i]);
            plat_rmutex_unlock(&lazy[i]);
        }
    }
}
int main(void) {
    int result = 0;
    plat_event_init(&started, 0, 0); plat_event_init(&proceed, 0, 0);
    plat_rmutex_lock(&mutex); plat_rmutex_lock(&mutex);
    PlatThread *other = plat_thread_new(contender, NULL, "recursive-contender");
    if (!other) return 1;
    plat_event_wait(&started);
    plat_rmutex_unlock(&mutex); // still held once, must not admit contender
    plat_event_set(&proceed); plat_event_wait(&started);
    plat_rmutex_unlock(&mutex); plat_thread_join(other);
    result |= counter != 1 || failures;
    PlatThread *threads[THREADS];
    for (unsigned i = 0; i < THREADS; ++i) {
        threads[i] = plat_thread_new(stress, NULL, "recursive-stress");
        if (!threads[i]) return 1;
    }
    for (unsigned i = 0; i < THREADS; ++i) plat_thread_join(threads[i]);
    result |= counter != 1 + THREADS * 1000 || failures;
    plat_event_init(&launch, 1, 0);
    for (unsigned i = 0; i < THREADS; ++i) {
        threads[i] = plat_thread_new(lazy_worker, NULL, "recursive-publication");
        if (!threads[i]) return 1;
    }
    plat_event_set(&launch);
    for (unsigned i = 0; i < THREADS; ++i) plat_thread_join(threads[i]);
    for (unsigned i = 0; i < LOCKS; ++i) result |= counts[i] != THREADS * 100;
    printf("%s recursive mutex: partial unlock exclusion, 8000 nested updates, 32 lazy-publication locks\n",
        result ? "FAIL" : "PASS");
    return result != 0;
}
