#include "present_counters.h"

void lab_present_counters_init(LabPresentCounters *counters) {
    *counters = (LabPresentCounters){0};
}

void lab_present_counters_record(LabPresentCounters *counters,
    const LabPresentSample *sample) {
    ++counters->frames;
    counters->cpu_total_ns += sample->cpu_ns;
    counters->gpu_total_ns += sample->gpu_ns;
    counters->wait_total_ns += sample->wait_ns;
    if (!sample->interval_ns) return;

    ++counters->gaps;
    counters->interval_total_ns += sample->interval_ns;
    uint64_t largest = sample->cpu_ns;
    unsigned culprit = 0; // 0 CPU replay, 1 GPU execution, 2 wait time
    if (sample->gpu_ns > largest) {
        largest = sample->gpu_ns;
        culprit = 1;
    }
    if (sample->wait_ns > largest) {
        largest = sample->wait_ns;
        culprit = 2;
    }
    if (sample->interval_ns > counters->worst_interval_ns) {
        counters->worst_interval_ns = sample->interval_ns;
        counters->worst_counter_ns = largest;
    }
    if (sample->interval_ns <= LAB_PRESENT_LONG_FRAME_NS) return;

    ++counters->long_gaps;
    if (largest * 2 < sample->interval_ns) {
        ++counters->unexplained;
        return;
    }
    if (culprit == 0) ++counters->cpu_bound;
    else if (culprit == 1) ++counters->gpu_bound;
    else ++counters->wait_bound;
}
