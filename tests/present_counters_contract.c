#include "present_counters.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "present counters contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)
#define MS(value) (UINT64_C(1000000) * (uint64_t)(value))

static void record(LabPresentCounters *counters, uint64_t cpu_ns, uint64_t gpu_ns,
    uint64_t wait_ns, uint64_t interval_ns) {
    LabPresentSample sample = {cpu_ns, gpu_ns, wait_ns, interval_ns};
    lab_present_counters_record(counters, &sample);
}

int main(void) {
    LabPresentCounters counters;
    lab_present_counters_init(&counters);

    // The first frame has no interval gap but still contributes counter totals.
    record(&counters, 1000, 2000, 3000, 0);
    CHECK(counters.frames == 1 && counters.gaps == 0 && counters.long_gaps == 0);

    // Each long gap is attributed to the counter that covers at least half of it.
    record(&counters, MS(40), MS(5), MS(2), MS(50));
    CHECK(counters.long_gaps == 1 && counters.cpu_bound == 1);
    record(&counters, MS(2), MS(45), MS(3), MS(50));
    CHECK(counters.long_gaps == 2 && counters.gpu_bound == 1);
    record(&counters, MS(1), MS(2), MS(30), MS(50));
    CHECK(counters.long_gaps == 3 && counters.wait_bound == 1);

    // No counter covers half of a 100 ms gap, so the gap stays unexplained.
    record(&counters, MS(5), MS(5), MS(5), MS(100));
    CHECK(counters.long_gaps == 4 && counters.unexplained == 1);
    CHECK(counters.worst_interval_ns == MS(100));
    CHECK(counters.worst_counter_ns == MS(5));

    // A short gap counts toward the trace but is not a long-gap event.
    record(&counters, MS(3), MS(4), MS(1), MS(10));
    CHECK(counters.gaps == 5 && counters.long_gaps == 4);

    // An equal CPU and GPU time breaks the tie toward CPU replay.
    record(&counters, MS(25), MS(25), MS(1), MS(50));
    CHECK(counters.long_gaps == 5 && counters.cpu_bound == 2);

    CHECK(counters.frames == 7 && counters.gaps == 6);
    CHECK(counters.cpu_total_ns == 1000 + MS(76));
    CHECK(counters.gpu_total_ns == 2000 + MS(86));
    CHECK(counters.wait_total_ns == 3000 + MS(42));
    CHECK(counters.interval_total_ns == MS(310));
    printf("PASS present counter correlation: frames=%llu gaps=%llu long_gaps=%llu "
        "cpu_bound=%llu gpu_bound=%llu wait_bound=%llu unexplained=%llu\n",
        (unsigned long long)counters.frames, (unsigned long long)counters.gaps,
        (unsigned long long)counters.long_gaps, (unsigned long long)counters.cpu_bound,
        (unsigned long long)counters.gpu_bound, (unsigned long long)counters.wait_bound,
        (unsigned long long)counters.unexplained);
    return 0;
}
