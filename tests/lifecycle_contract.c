// Original ownership, timeout and publication tests; no guest scheduling.
#include "platform.h"
#include <stdio.h>

enum { ROUNDS = 64 };
static PlatEvent gate, complete;
static PlatMutex lock = PLAT_MUTEX_INIT;
static PlatCond changed = PLAT_COND_INIT;
static int published, arrived;

static void blocked(void *arg) {
    plat_event_wait(&gate);
    published = *(const int *)arg;
}

static void detached(void *arg) {
    (void)arg;
    plat_event_wait(&gate);
    plat_mutex_lock(&lock);
    ++arrived;
    plat_cond_broadcast(&changed);
    plat_mutex_unlock(&lock);
}

static void immediate(void *arg) {
    (void)arg;
    plat_event_set(&complete);
}

static int expect(int ok, const char *name) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return !ok;
}

int main(void) {
    int failures = 0, value = 0x123456;
    plat_event_init(&gate, 1, 0);
    plat_event_init(&complete, 1, 0);
    PlatThread *thread = plat_thread_new(blocked, &value, "timed-join");
    if (!thread) return 1;
    failures += expect(!plat_thread_join_ns(thread, 0), "zero-time join retains running handle");
    uint64_t start = plat_now_ns();
    failures += expect(!plat_thread_join_ns(thread, 2000000), "timed join expires behind closed gate");
    failures += expect(plat_now_ns() - start >= 2000000, "timed join monotonic lower bound");
    plat_event_set(&gate);
    int joined = plat_thread_join_ns(thread, UINT64_C(5000000000));
    failures += expect(joined, "timed join consumes completed handle");
    if (!joined) plat_thread_join(thread);
    failures += expect(published == value, "timed join publishes ordinary callback writes");

    int completed_ok = 1;
    for (unsigned round = 0; round < ROUNDS; ++round) {
        plat_event_reset(&complete);
        thread = plat_thread_new(immediate, NULL, "completed-detach");
        if (!thread) { completed_ok = 0; break; }
        completed_ok &= plat_event_wait_ns(&complete, UINT64_C(5000000000));
        // Exercises detach racing the callback's final reference release.
        plat_thread_detach(thread);
    }
    failures += expect(completed_ok, "detach during callback completion preserves ownership");

    plat_event_reset(&gate);
    arrived = 0;
    int created = 0;
    for (unsigned round = 0; round < 4; ++round) {
        thread = plat_thread_new(detached, NULL, "blocked-detach");
        if (!thread) { ++failures; break; }
        plat_thread_detach(thread);
        ++created;
    }
    for (unsigned round = 0; round < 4; ++round) {
        if (!plat_thread_spawn(detached, NULL, "spawn", 0)) { ++failures; break; }
        ++created;
    }
    plat_event_set(&gate);
    plat_mutex_lock(&lock);
    start = plat_now_ns();
    while (arrived != created && plat_now_ns() - start < UINT64_C(10000000000))
        (void)plat_cond_wait_ns(&changed, &lock, 10000000);
    failures += expect(arrived == created, "detached/spawned callbacks survive handle release");
    plat_mutex_unlock(&lock);
    failures += expect(!plat_thread_spawn(NULL, NULL, "invalid", 0)
        && !plat_thread_spawn(immediate, NULL, "invalid-stack", 1),
        "spawn propagates invalid request failures");
    // Detached callbacks use only process-lifetime data. No resource is freed
    // based on the arrival predicate; native teardown may still be finishing.
    return failures != 0;
}
