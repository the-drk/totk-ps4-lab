// Overlapping live native threads must have stable, distinct OS identifiers.
#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#endif

enum { COUNT = 8 };
static uint32_t ids[COUNT];
static unsigned ready, release;
static void *worker(void *raw) {
    size_t index = (size_t)raw;
    uint32_t id = plat_thread_id();
    ids[index] = id;
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&release, __ATOMIC_ACQUIRE)) plat_yield();
    for (unsigned i = 0; i < 10000; ++i) {
        if (plat_thread_id() != id) return (void *)1;
        plat_yield();
    }
#if defined(__linux__)
    if (id != (uint32_t)syscall(SYS_gettid)) return (void *)1;
#endif
    return NULL;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); abort(); } } while (0)
int main(void) {
    uint32_t main_id = plat_thread_id();
    REQUIRE(main_id);
    pthread_t threads[COUNT];
    for (size_t i = 0; i < COUNT; ++i) REQUIRE(!pthread_create(&threads[i], NULL, worker, (void *)i));
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != COUNT) plat_yield();
    for (unsigned i = 0; i < COUNT; ++i) {
        REQUIRE(ids[i] && ids[i] != main_id);
        for (unsigned j = 0; j < i; ++j) REQUIRE(ids[i] != ids[j]);
    }
    __atomic_store_n(&release, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < COUNT; ++i) {
        void *result;
        REQUIRE(!pthread_join(threads[i], &result) && !result);
    }
    REQUIRE(plat_thread_id() == main_id);
    puts("PASS native thread identity and yield: eight live unique IDs, 80000 stable queries, native Linux oracle when available");
    return 0;
}
