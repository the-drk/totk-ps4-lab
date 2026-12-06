// Original synthetic integration test; not lifted code or a guest scheduler.
#include "cpu.h"
#include "platform.h"
#include <stdio.h>

enum { WORKERS = 4, ITERATIONS = 2000, RETRY_LIMIT = 1000000 };
typedef struct {
    Cpu *cpu;
    unsigned char *memory;
    unsigned id;
    int failures;
    PlatEvent done;
} Worker;

// The upstream API has no event destruction; event storage is process-lifetime.
static PlatEvent start;
static Worker workers[WORKERS];
static uint64_t *counter;

static void run_worker(void *raw) {
    Worker *w = raw;
    Cpu *c = w->cpu;
    uint64_t address = (uintptr_t)w->memory;
    plat_event_wait(&start);
    c->x[0] = w->id + 1;
    rt_fpcr_threshold(c);
    w->failures += c->fp_th_s[0] != 0x1p-126f || c->fp_th_d[0] != 0x1p-1022;
    // Deliberately unaligned ordinary loads/stores, in worker-private storage.
    ST8(address, 0xa5);
    ST16(address + 1, 0x1234);
    ST32(address + 3, 0x89abcdefu);
    ST64(address + 7, UINT64_C(0xfedcba9876543210));
    w->failures += LD8(address) != 0xa5 || LD16(address + 1) != 0x1234
        || LD32(address + 3) != 0x89abcdefu
        || LD64(address + 7) != UINT64_C(0xfedcba9876543210);
    w->failures += adds64(c, UINT64_MAX, 1) != 0;
    w->failures += !COND_EQ(c) || !COND_CS(c) || COND_VS(c);
    w->failures += subs32(c, 0, 1) != UINT32_MAX;
    w->failures += !COND_MI(c) || !COND_CC(c) || !COND_NE(c);

    for (unsigned i = 0; i < ITERATIONS; ++i) {
        unsigned retry;
        for (retry = 0; retry < RETRY_LIMIT; ++retry) {
            uint64_t old = ldx64(c, (uintptr_t)counter);
            if (stx64(c, (uintptr_t)counter, old + 1) == 0) break;
        }
        if (retry == RETRY_LIMIT) { ++w->failures; break; }
        c->x[1] = adds64(c, c->x[1], c->x[0]);
    }
    plat_event_set(&w->done);
}

int main(void) {
    int failures = 0;
    counter = plat_aligned_alloc(sizeof(*counter), 64);
    if (!counter) return 1;
    stl64((uintptr_t)counter, 0);
    // A deterministic intervening store must invalidate the value-based CAS.
    Cpu monitor = {0};
    (void)ldx64(&monitor, (uintptr_t)counter);
    stl64((uintptr_t)counter, 7);
    failures += stx64(&monitor, (uintptr_t)counter, 9) != 1;
    failures += lda64((uintptr_t)counter) != 7;
    // A successful store consumes this helper's monitor.
    (void)ldx64(&monitor, (uintptr_t)counter);
    failures += stx64(&monitor, (uintptr_t)counter, 8) != 0;
    failures += stx64(&monitor, (uintptr_t)counter, 9) != 1;
    stl64((uintptr_t)counter, 0);

    plat_event_init(&start, 1, 0);
    PlatThread *threads[WORKERS] = {0};
    unsigned created = 0;
    for (unsigned i = 0; i < WORKERS; ++i) {
        Worker *w = &workers[i];
        w->id = i;
        w->cpu = plat_aligned_alloc(sizeof(Cpu), 64);
        w->memory = plat_aligned_alloc(64, 64);
        if (!w->cpu || !w->memory) { ++failures; break; }
        memset(w->cpu, 0, sizeof(Cpu));
        w->cpu->excl_addr = UINT64_MAX;
        plat_event_init(&w->done, 1, 0);
        threads[i] = plat_thread_new(run_worker, w, "cpu-contract");
        if (!threads[i]) { ++failures; break; }
        ++created;
    }
    plat_event_set(&start);
    for (unsigned i = 0; i < created; ++i) {
        Worker *w = &workers[i];
        failures += !plat_event_wait_ns(&w->done, UINT64_C(10000000000));
        // Join even on timeout: never free state while a worker can access it.
        plat_thread_join(threads[i]);
        failures += w->failures;
        failures += w->cpu->x[0] != i + 1;
        failures += w->cpu->x[1] != (uint64_t)ITERATIONS * (i + 1);
    }
    failures += lda64((uintptr_t)counter) != (uint64_t)created * ITERATIONS;
    for (unsigned i = 0; i < WORKERS; ++i) {
        plat_aligned_free(workers[i].memory);
        plat_aligned_free(workers[i].cpu);
    }
    plat_aligned_free(counter);
    printf("%s CPU/platform integration: workers=%u, expected increments=%u, failures=%d\n",
           failures ? "FAIL" : "PASS", created, created * ITERATIONS, failures);
    return failures != 0;
}
