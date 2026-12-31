#ifndef LAB_PRESENT_COUNTERS_H
#define LAB_PRESENT_COUNTERS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Hosted model that correlates per-frame CPU replay, GPU execution and wait
// counters with the presentation interval trace. The model reports which
// counter explains each long presentation gap without changing the baseline
// readbacks or presentation path.
enum {
    LAB_PRESENT_LONG_FRAME_NS = 25000000,
};

typedef struct {
    uint64_t cpu_ns;      // CPU replay: record and submit
    uint64_t gpu_ns;      // GPU execution time for the retired frame
    uint64_t wait_ns;     // acquire, fence and present waits on the CPU
    uint64_t interval_ns; // presentation interval; zero on the first frame
} LabPresentSample;

typedef struct {
    uint64_t frames;
    uint64_t gaps;
    uint64_t long_gaps;
    uint64_t cpu_bound;
    uint64_t gpu_bound;
    uint64_t wait_bound;
    uint64_t unexplained;
    uint64_t cpu_total_ns;
    uint64_t gpu_total_ns;
    uint64_t wait_total_ns;
    uint64_t interval_total_ns;
    uint64_t worst_interval_ns;
    uint64_t worst_counter_ns;
} LabPresentCounters;

void lab_present_counters_init(LabPresentCounters *counters);

// Record one frame. A long interval gap is attributed to its largest counter
// when that counter covers at least half of the gap; otherwise it is counted
// as unexplained. Ties prefer CPU replay, then GPU execution, then wait time.
void lab_present_counters_record(LabPresentCounters *counters,
    const LabPresentSample *sample);

#ifdef __cplusplus
}
#endif

#endif
