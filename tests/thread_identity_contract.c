// Overlapping live native threads must have stable, distinct OS identifiers.
#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#if defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#endif

enum { COUNT = 8 };
static uint32_t ids[COUNT];
static uint64_t cpu_before[COUNT], cpu_after[COUNT];
static unsigned ready, release;
static uint32_t churn_id;
static unsigned churn_ready, churn_exit, observer_done;
static void *short_lived(void *unused) {
    (void)unused;
    __atomic_store_n(&churn_id, plat_thread_id(), __ATOMIC_RELEASE);
    __atomic_store_n(&churn_ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&churn_exit, __ATOMIC_ACQUIRE)) plat_yield();
    return NULL;
}
static void *observer(void *unused) {
    (void)unused;
    while (!__atomic_load_n(&observer_done, __ATOMIC_ACQUIRE)) {
        uint32_t id = __atomic_load_n(&churn_id, __ATOMIC_ACQUIRE);
        (void)plat_thread_cpu_ns(id);
        (void)plat_thread_cycles(id);
        plat_thread_cycles_forget(id);
    }
    return NULL;
}
static void *worker(void *raw) {
    size_t index = (size_t)raw;
    uint32_t id = plat_thread_id();
    ids[index] = id;
    cpu_before[index] = plat_thread_cpu_ns(id);
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&release, __ATOMIC_ACQUIRE)) plat_yield();
    for (unsigned i = 0; i < 10000; ++i) {
        if (plat_thread_id() != id) return (void *)1;
        plat_yield();
    }
    cpu_after[index] = plat_thread_cpu_ns(id);
    if (!cpu_before[index] || cpu_after[index] <= cpu_before[index]) return (void *)1;
#if defined(__linux__)
    if (id != (uint32_t)syscall(SYS_gettid)) return (void *)1;
#endif
    return NULL;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); abort(); } } while (0)
int main(void) {
    uint32_t main_id = plat_thread_id();
    REQUIRE(main_id);
    REQUIRE(!plat_thread_cpu_ns(0) && !plat_thread_cpu_ns(UINT32_MAX));
    struct timespec native;
    REQUIRE(!clock_gettime(CLOCK_THREAD_CPUTIME_ID, &native));
    uint64_t observed = plat_thread_cpu_ns(main_id);
    uint64_t native_ns = (uint64_t)native.tv_sec * 1000000000u + (uint64_t)native.tv_nsec;
    REQUIRE(observed >= native_ns && observed - native_ns < 100000000u);
    pthread_t threads[COUNT];
    for (size_t i = 0; i < COUNT; ++i) REQUIRE(!pthread_create(&threads[i], NULL, worker, (void *)i));
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != COUNT) plat_yield();
    for (unsigned i = 0; i < COUNT; ++i) {
        REQUIRE(ids[i] && ids[i] != main_id);
        REQUIRE(plat_thread_cpu_ns(ids[i]) >= cpu_before[i] && cpu_before[i]);
        for (unsigned j = 0; j < i; ++j) REQUIRE(ids[i] != ids[j]);
    }
    __atomic_store_n(&release, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < COUNT; ++i) {
        void *result;
        REQUIRE(!pthread_join(threads[i], &result) && !result);
        REQUIRE(!plat_thread_cpu_ns(ids[i]));
        plat_thread_cycles_forget(ids[i]);
    }
    REQUIRE(plat_thread_id() == main_id);
    REQUIRE(plat_thread_cycles(main_id) >= observed);
    // Query clocks while targets repeatedly exit. A post-join lookup must be
    // retired even if an observer was reading across the destructor boundary.
    pthread_t readers[2];
    for (unsigned i = 0; i < 2; ++i) REQUIRE(!pthread_create(&readers[i], NULL, observer, NULL));
    for (unsigned round = 0; round < 64; ++round) {
        __atomic_store_n(&churn_ready, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&churn_exit, 0, __ATOMIC_RELEASE);
        pthread_t target;
        REQUIRE(!pthread_create(&target, NULL, short_lived, NULL));
        while (!__atomic_load_n(&churn_ready, __ATOMIC_ACQUIRE)) plat_yield();
        uint32_t id = __atomic_load_n(&churn_id, __ATOMIC_ACQUIRE);
        REQUIRE(plat_thread_cpu_ns(id));
        __atomic_store_n(&churn_exit, 1, __ATOMIC_RELEASE);
        REQUIRE(!pthread_join(target, NULL));
        REQUIRE(!plat_thread_cpu_ns(id));
    }
    __atomic_store_n(&observer_done, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 2; ++i) REQUIRE(!pthread_join(readers[i], NULL));
    puts("PASS native identity/yield/accounting: eight live unique IDs, 80000 stable queries, native CPU-clock oracle, cross-thread queries, 64 exit races with two observers and retirement");
    return 0;
}
