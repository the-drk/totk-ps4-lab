// Synthetic lifecycle/publication checks; no guest threads or scheduler emulation.
#include "platform.h"
#include <stdio.h>

enum { WORKERS = 4, ROUNDS = 32 };
static PlatOnce once = PLAT_ONCE_INIT;
static int published;
static volatile int32_t callback_count;
static volatile int32_t failures;

static void initialize(void *arg) {
    plat_inc32(&callback_count);
    plat_sleep_ms(2);
    published = *(const int *)arg;
}

static void worker(void *arg) {
    plat_once(&once, initialize, arg);
    // Read is safe only after plat_once's acquire observes callback completion.
    if (published != 12345) plat_inc32(&failures);
}

int main(void) {
    const int value = 12345;
    for (int round = 0; round < ROUNDS; ++round) {
        once.state = 0;
        published = 0;
        callback_count = 0;
        PlatThread *threads[WORKERS] = {0};
        for (int i = 0; i < WORKERS; ++i) {
            threads[i] = plat_thread_new(worker, (void *)&value, "contract-worker");
            if (!threads[i]) {
                for (int j = 0; j < i; ++j) plat_thread_join(threads[j]);
                puts("FAIL thread creation");
                return 1;
            }
        }
        for (int i = 0; i < WORKERS; ++i) plat_thread_join(threads[i]);
        if (callback_count != 1 || published != value) ++failures;
        plat_once(&once, initialize, (void *)&value);
        if (callback_count != 1) ++failures;
    }
    if (plat_thread_new(NULL, NULL, NULL) != NULL) ++failures;
    PlatThread *invalid = plat_thread_new_ex(worker, (void *)&value, NULL, 1);
    if (invalid) {
        plat_thread_join(invalid);
        ++failures;
    }
    printf("%s thread lifecycle/once: %d rounds x %d threads; failures=%d\n",
           failures ? "FAIL" : "PASS", ROUNDS, WORKERS, (int)failures);
    return failures != 0;
}
