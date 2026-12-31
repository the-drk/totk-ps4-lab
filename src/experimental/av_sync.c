#include "av_sync.h"

#include <stddef.h>
#include <string.h>

void lab_av_sync_init(LabAvSync *sync) {
    if (!sync) return;
    memset(sync, 0, sizeof(*sync));
}

LabAvResult lab_av_sync_record(LabAvSync *sync, const LabAvFrame *frame,
    uint64_t latency_budget, uint64_t drift_budget) {
    if (!sync || !frame) return LAB_AV_INVALID;
    if (frame->present_ts < frame->input_ts) return LAB_AV_INVALID;
    if (sync->frames > 0 && frame->present_ts <= sync->last_present_ts)
        return LAB_AV_INVALID;
    if (sync->frames >= LAB_AV_RING) return LAB_AV_FULL;
    uint64_t latency = frame->present_ts - frame->input_ts;
    uint64_t drift = frame->audio_ts >= frame->video_pts
        ? frame->audio_ts - frame->video_pts
        : frame->video_pts - frame->audio_ts;
    sync->ring[sync->head] = *frame;
    sync->head = (sync->head + 1) % LAB_AV_RING;
    sync->frames++;
    sync->last_present_ts = frame->present_ts;
    if (latency > sync->max_latency) sync->max_latency = latency;
    if (drift > sync->max_drift) sync->max_drift = drift;
    if (latency > latency_budget) sync->late_inputs++;
    if (drift > drift_budget) sync->drift_violations++;
    return LAB_AV_OK;
}

LabAvResult lab_av_sync_report(const LabAvSync *sync, uint64_t *frames,
    uint64_t *max_latency, uint64_t *max_drift,
    uint64_t *late_inputs, uint64_t *drift_violations) {
    if (!sync) return LAB_AV_INVALID;
    if (frames) *frames = sync->frames;
    if (max_latency) *max_latency = sync->max_latency;
    if (max_drift) *max_drift = sync->max_drift;
    if (late_inputs) *late_inputs = sync->late_inputs;
    if (drift_violations) *drift_violations = sync->drift_violations;
    return LAB_AV_OK;
}
