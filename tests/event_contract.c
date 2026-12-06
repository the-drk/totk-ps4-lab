// Original synthetic event tests. No reliance on arbitrary worker-start sleeps.
#include "platform.h"
#include <stdio.h>

enum { WORKERS = 4 };
static PlatEvent manual;
static PlatEvent automatic;
static PlatEvent completed;
static PlatMutex progress_lock = PLAT_MUTEX_INIT;
static PlatCond progress_changed = PLAT_COND_INIT;
static int started;
static int passed;

static int expect(int value, const char *name) {
    printf("%s %s\n", value ? "PASS" : "FAIL", name);
    return !value;
}

static void worker(void *raw) {
    PlatEvent *event = raw;
    plat_mutex_lock(&progress_lock);
    ++started;
    plat_cond_broadcast(&progress_changed);
    plat_mutex_unlock(&progress_lock);
    plat_event_wait(event);
    plat_mutex_lock(&progress_lock);
    ++passed;
    if (passed == WORKERS) plat_event_set(&completed);
    plat_cond_broadcast(&progress_changed);
    plat_mutex_unlock(&progress_lock);
}

static int start_workers(PlatThread **threads, PlatEvent *event) {
    for (int i = 0; i < WORKERS; ++i) {
        threads[i] = plat_thread_new(worker, event, "event-waiter");
        if (!threads[i]) {
            // Release and join already-started workers before the aggregate
            // runner continues. Auto events need one acknowledged token each.
            for (int token = 1; token <= i; ++token) {
                plat_event_set(event);
                plat_mutex_lock(&progress_lock);
                while (passed < token) plat_cond_wait(&progress_changed, &progress_lock);
                plat_mutex_unlock(&progress_lock);
            }
            for (int j = 0; j < i; ++j) plat_thread_join(threads[j]);
            return 0;
        }
    }
    plat_mutex_lock(&progress_lock);
    while (started != WORKERS) plat_cond_wait(&progress_changed, &progress_lock);
    plat_mutex_unlock(&progress_lock);
    return 1;
}

int main(void) {
    int failures = 0;
    plat_event_init(&manual, 1, 0);
    plat_event_init(&automatic, 0, 1);
    plat_event_init(&completed, 1, 0);
    failures += expect(plat_event_wait_ns(&automatic, 0), "initial auto signal consumed without blocking");
    failures += expect(!plat_event_wait_ns(&automatic, 0), "auto signal consumed once");
    plat_event_set(&automatic);
    plat_event_set(&automatic);
    failures += expect(plat_event_wait_ns(&automatic, 0) && !plat_event_wait_ns(&automatic, 0),
                       "repeated auto sets coalesce");
    uint64_t start = plat_now_ns();
    failures += expect(!plat_event_wait_ns(&manual, 3000000) && plat_now_ns() - start >= 3000000,
                       "unset event observes timeout");
    plat_event_set(&manual);
    failures += expect(plat_event_wait_ns(&manual, 0) && plat_event_wait_ns(&manual, 0),
                       "manual signal persists across waits");
    plat_event_reset(&manual);
    failures += expect(!plat_event_wait_ns(&manual, 0), "manual reset clears retained signal");

    PlatThread *threads[WORKERS] = {0};
    if (!start_workers(threads, &manual)) return 1;
    plat_event_set(&manual);
    failures += expect(plat_event_wait_ns(&completed, 2000000000), "manual broadcast releases all waiters");
    for (int i = 0; i < WORKERS; ++i) plat_thread_join(threads[i]);
    started = passed = 0;
    plat_event_reset(&completed);
    if (!start_workers(threads, &automatic)) return 1;
    for (int token = 1; token <= WORKERS; ++token) {
        plat_event_set(&automatic);
        plat_mutex_lock(&progress_lock);
        while (passed < token) plat_cond_wait(&progress_changed, &progress_lock);
        failures += expect(passed == token, "one auto set releases exactly one waiter");
        plat_mutex_unlock(&progress_lock);
    }
    for (int i = 0; i < WORKERS; ++i) plat_thread_join(threads[i]);
    failures += expect(!plat_event_wait_ns(&automatic, 0), "no residual auto token after worker consumption");
    return failures != 0;
}
