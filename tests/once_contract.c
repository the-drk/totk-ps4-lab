// Blocking once publication with deterministic wait observation, no timing sleeps.
#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

enum { THREADS = 16, OBJECTS = 64 };
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int hold, callback_entered, waiters;
static _Thread_local int observe_wait;
static PlatOnce blocked = PLAT_ONCE_INIT, independent = PLAT_ONCE_INIT;
static PlatOnce objects[OBJECTS];
static int calls[OBJECTS], values[OBJECTS], published, independent_value;
static volatile int32_t failures, sleeps;
static void checked(int rc) { if (rc) abort(); }
int __real_pthread_cond_wait(pthread_cond_t *, pthread_mutex_t *);
int __wrap_pthread_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex) {
    if (observe_wait) {
        observe_wait = 0;
        checked(pthread_mutex_lock(&gate)); ++waiters;
        checked(pthread_cond_broadcast(&changed)); checked(pthread_mutex_unlock(&gate));
    }
    return __real_pthread_cond_wait(condition, mutex);
}
void __real_plat_sleep_ms(uint32_t);
void __wrap_plat_sleep_ms(uint32_t ms) { plat_inc32(&sleeps); __real_plat_sleep_ms(ms); }
static void independent_init(void *raw) { (void)raw; independent_value = 7391; }
static void blocked_init(void *raw) {
    (void)raw;
    checked(pthread_mutex_lock(&gate)); callback_entered = 1;
    checked(pthread_cond_broadcast(&changed));
    while (hold) checked(pthread_cond_wait(&changed, &gate));
    checked(pthread_mutex_unlock(&gate));
    // Distinct-object nesting is valid: callbacks cannot run under once_gate.
    plat_once(&independent, independent_init, NULL);
    published = independent_value + 17;
}
static void blocked_worker(void *raw) {
    observe_wait = (int)(uintptr_t)raw;
    plat_once(&blocked, blocked_init, NULL);
    if (published != 7408 || independent_value != 7391) plat_inc32(&failures);
}
static void initialize(void *raw) {
    uintptr_t i = (uintptr_t)raw;
    ++calls[i]; values[i] = (int)i * 31 + 9;
    if (i + 1 < OBJECTS) plat_once(&objects[i + 1], initialize, (void *)(i + 1));
}
static void many_worker(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    for (unsigned round = 0; round < 100; ++round) {
        for (unsigned j = 0; j < OBJECTS; ++j) {
            uintptr_t i = (j + id) % OBJECTS;
            plat_once(&objects[i], initialize, (void *)i);
            if (values[i] != (int)i * 31 + 9) plat_inc32(&failures);
        }
    }
}
static void forbidden(void *raw) { (void)raw; plat_inc32(&failures); }
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    hold = 1;
    PlatThread *threads[THREADS];
    threads[0] = plat_thread_new(blocked_worker, NULL, "once-owner"); REQUIRE(threads[0]);
    checked(pthread_mutex_lock(&gate));
    while (!callback_entered) checked(pthread_cond_wait(&changed, &gate));
    checked(pthread_mutex_unlock(&gate));
    for (unsigned i = 1; i < THREADS; ++i) {
        threads[i] = plat_thread_new(blocked_worker, (void *)1, "once-waiter"); REQUIRE(threads[i]);
    }
    checked(pthread_mutex_lock(&gate));
    while (waiters < THREADS - 1) checked(pthread_cond_wait(&changed, &gate));
    hold = 0; checked(pthread_cond_broadcast(&changed)); checked(pthread_mutex_unlock(&gate));
    for (unsigned i = 0; i < THREADS; ++i) plat_thread_join(threads[i]);
    REQUIRE(!failures && !sleeps && blocked.state == 2 && independent.state == 2);
    for (uintptr_t i = 0; i < THREADS; ++i) {
        threads[i] = plat_thread_new(many_worker, (void *)i, "once-many"); REQUIRE(threads[i]);
    }
    for (unsigned i = 0; i < THREADS; ++i) plat_thread_join(threads[i]);
    for (unsigned i = 0; i < OBJECTS; ++i) REQUIRE(calls[i] == 1 && objects[i].state == 2);
    // Completed objects must ignore a different callback/argument on the fast
    // path; callback identity is not part of the once state machine.
    for (unsigned i = 0; i < OBJECTS; ++i) plat_once(&objects[i], forbidden, NULL);
    REQUIRE(!failures && !sleeps);
    puts("PASS blocking once: 15 parked waiters, nested independent callbacks, 102400 published reads");
    return 0;
}
