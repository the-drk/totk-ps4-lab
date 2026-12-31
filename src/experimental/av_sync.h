#ifndef LAB_AV_SYNC_H
#define LAB_AV_SYNC_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for input-to-present latency and audio/video drift accounting.
// Timestamps are synthetic media clock samples at 48 kHz. It records a bounded
// window and counts budget violations. It does not measure console latency,
// device queueing or presentation timing.
enum { LAB_AV_RING = 4 };

typedef enum {
    LAB_AV_OK,
    LAB_AV_INVALID,
    LAB_AV_FULL,
} LabAvResult;

typedef struct {
    uint64_t input_ts;
    uint64_t present_ts;
    uint64_t audio_ts;
    uint64_t video_pts;
} LabAvFrame;

typedef struct {
    uint64_t frames;
    uint64_t max_latency;
    uint64_t max_drift;
    uint64_t late_inputs;
    uint64_t drift_violations;
    uint64_t last_present_ts;
    LabAvFrame ring[LAB_AV_RING];
    uint32_t head;
} LabAvSync;

void lab_av_sync_init(LabAvSync *sync);

// Record one presented frame. Present timestamps must increase strictly and may
// not precede the input timestamp. Latency above latency_budget counts as a late
// input; absolute audio/video timestamp difference above drift_budget counts as
// a drift violation. A full window fails without changing the record.
LabAvResult lab_av_sync_record(LabAvSync *sync, const LabAvFrame *frame,
    uint64_t latency_budget, uint64_t drift_budget);

LabAvResult lab_av_sync_report(const LabAvSync *sync, uint64_t *frames,
    uint64_t *max_latency, uint64_t *max_drift,
    uint64_t *late_inputs, uint64_t *drift_violations);

#endif
