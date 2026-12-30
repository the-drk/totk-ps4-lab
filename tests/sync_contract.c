// Original synthetic lock/publication checks; all waits bounded by CTest timeout.
#include "platform.h"
#include <stdio.h>

enum { THREADS = 4, ITERATIONS = 500 };
static PlatMutex mutex = PLAT_MUTEX_INIT;
static PlatCond condition = PLAT_COND_INIT;
static int counter;
static int waiting;
static int ready;
static int observed;

static void increment(void *arg) {
    (void)arg;
    for (int i = 0; i < ITERATIONS; ++i) {
        plat_mutex_lock(&mutex);
        ++counter;
        plat_mutex_unlock(&mutex);
    }
}

static void waiter(void *arg) {
    (void)arg;
    plat_mutex_lock(&mutex);
    ++waiting;
    plat_cond_broadcast(&condition);
    while (!ready) plat_cond_wait(&condition, &mutex);
    observed += counter == 12345;
    plat_mutex_unlock(&mutex);
}

static int expect(int value, const char *name) {
    printf("%s %s\n", value ? "PASS" : "FAIL", name);
    return !value;
}

int main(void) {
    int failures = 0;
    PlatThread *threads[THREADS];
    // Concurrent first use exercises publication of the zero-initialized lock.
    for (int i = 0; i < THREADS; ++i) {
        threads[i] = plat_thread_new(increment, NULL, "sync-worker");
        if (!threads[i]) {
            for (int j = 0; j < i; ++j) plat_thread_join(threads[j]);
            return 1;
        }
    }
    for (int i = 0; i < THREADS; ++i) plat_thread_join(threads[i]);
    failures += expect(counter == THREADS * ITERATIONS, "exclusive contention preserves increments");
    plat_mutex_lock_shared(&mutex);
    failures += expect(plat_mutex_trylock_shared(&mutex), "overlapping shared acquisition");
    failures += expect(!plat_mutex_trylock(&mutex), "reader excludes writer");
    plat_mutex_unlock_shared(&mutex);
    plat_mutex_unlock_shared(&mutex);
    plat_mutex_lock(&mutex);
    failures += expect(!plat_mutex_trylock_shared(&mutex) && !plat_mutex_trylock(&mutex),
                       "exclusive owner excludes other acquisition");
    uint64_t start = plat_now_ns();
    int signaled;
    do {
        signaled = plat_cond_wait_ns(&condition, &mutex, 2000000);
    } while (signaled); // Spurious wakes are legal; predicate still false.
    failures += expect(plat_now_ns() - start >= 2000000, "monotonic timeout");
    failures += expect(!plat_mutex_trylock(&mutex), "timeout reacquires exclusive lock");
    failures += expect(!condition.p, "timeout retires the last waiter");
    plat_mutex_unlock(&mutex);
    for (int i = 0; i < THREADS; ++i) {
        threads[i] = plat_thread_new(waiter, NULL, "condition-waiter");
        if (!threads[i]) {
            plat_mutex_lock(&mutex);
            ready = 1;
            plat_cond_broadcast(&condition);
            plat_mutex_unlock(&mutex);
            for (int j = 0; j < i; ++j) plat_thread_join(threads[j]);
            return 1;
        }
    }
    plat_mutex_lock(&mutex);
    while (waiting != THREADS) plat_cond_wait(&condition, &mutex);
    counter = 12345;
    ready = 1;
    plat_cond_broadcast(&condition);
    plat_mutex_unlock(&mutex);
    for (int i = 0; i < THREADS; ++i) plat_thread_join(threads[i]);
    failures += expect(observed == THREADS, "broadcast and publication reach every waiter");
    // Signal with no waiter is legal; it is not a persistent event.
    plat_cond_signal(&condition);
    failures += expect(!condition.p, "broadcast and idle signal leave no waiter storage");
    for (int i = 0; i < 1000; ++i) {
        PlatCond transient = PLAT_COND_INIT;
        plat_cond_init(&transient);
        plat_cond_signal(&transient);
        plat_cond_broadcast(&transient);
        if (transient.p) return 1;
    }
    return failures != 0;
}
