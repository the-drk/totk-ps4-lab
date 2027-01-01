#include "upload_lifecycle.h"

#include <string.h>

static bool injected(LabUpload *state, LabUploadStep step) {
    if (!state->fail_enabled || state->fail_step != step) return false;
    state->faults++;
    return true;
}

static LabUploadBatch *inflight_batch(LabUpload *state, unsigned id) {
    if (id >= LAB_UPLOAD_MAX_BATCHES) return NULL;
    LabUploadBatch *batch = &state->batches[id];
    if (!batch->allocated || !batch->in_flight) return NULL;
    return batch;
}

static void discard_open(LabUpload *state) {
    LabUploadBatch *batch = &state->batches[state->open_id];
    batch->in_flight = false;
    batch->complete = false;
    batch->staged_bytes = 0;
    state->open = false;
    state->spare++;
}

static void retire_batch(LabUpload *state, unsigned id) {
    LabUploadBatch *batch = &state->batches[id];
    if (batch->staged_bytes > 0) {
        state->freed++;
        batch->staged_bytes = 0;
    }
    if (batch->seq > state->completed_seq) state->completed_seq = batch->seq;
    if (state->dead_count < LAB_UPLOAD_MAX_DEAD)
        state->dead_seq[state->dead_count++] = batch->seq;
    batch->in_flight = false;
    batch->complete = false;
    if (state->inflight > 0) state->inflight--;
    state->spare++;
    state->retired++;
}

void lab_upload_init(LabUpload *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
    state->fail_step = LAB_UPLOAD_STEP_NONE;
}

LabUploadResult lab_upload_fail_step(LabUpload *state, LabUploadStep step,
    bool enable) {
    if (!state || step < LAB_UPLOAD_STEP_NONE || step >= LAB_UPLOAD_STEP_COUNT
        || (enable && step == LAB_UPLOAD_STEP_NONE)) {
        if (state) state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    state->fail_step = step;
    state->fail_enabled = enable;
    return LAB_UPLOAD_OK;
}

LabUploadResult lab_upload_begin(LabUpload *state, unsigned *id) {
    if (!state || !id) {
        if (state) state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    if (state->open) {
        state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    unsigned slot = LAB_UPLOAD_MAX_BATCHES;
    if (state->spare > 0) {
        for (unsigned i = 0; i < state->created; ++i) {
            if (state->batches[i].allocated
                && !state->batches[i].in_flight) {
                slot = i;
                break;
            }
        }
        if (slot == LAB_UPLOAD_MAX_BATCHES) {
            state->rejected++;
            return LAB_UPLOAD_INVALID;
        }
    } else if (state->created < LAB_UPLOAD_MAX_BATCHES) {
        slot = state->created;
    } else {
        state->rejected++;
        return LAB_UPLOAD_FULL;
    }

    if (injected(state, LAB_UPLOAD_STEP_RESET_CMD)) return LAB_UPLOAD_FAULT;
    if (injected(state, LAB_UPLOAD_STEP_RESET_FENCE)) return LAB_UPLOAD_FAULT;
    if (injected(state, LAB_UPLOAD_STEP_BEGIN)) return LAB_UPLOAD_FAULT;

    LabUploadBatch *batch = &state->batches[slot];
    if (state->spare > 0) {
        state->spare--;
    } else {
        state->created++;
    }
    batch->allocated = true;
    batch->in_flight = false;
    batch->complete = false;
    batch->seq = 0;
    batch->staged_bytes = 0;
    state->open = true;
    state->open_id = slot;
    state->begins++;
    *id = slot;
    return LAB_UPLOAD_OK;
}

LabUploadResult lab_upload_stage(LabUpload *state, uint64_t bytes) {
    if (!state || !state->open || bytes == 0) {
        if (state) state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    LabUploadBatch *batch = &state->batches[state->open_id];
    if (bytes > UINT64_MAX - batch->staged_bytes) {
        state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    batch->staged_bytes += bytes;
    state->marks++;
    return LAB_UPLOAD_OK;
}

LabUploadResult lab_upload_flush(LabUpload *state, unsigned *id) {
    if (!state || !id) {
        if (state) state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    if (!state->open) {
        state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    unsigned slot = state->open_id;
    LabUploadBatch *batch = &state->batches[slot];
    if (injected(state, LAB_UPLOAD_STEP_FLUSH_ALLOC)) {
        discard_open(state);
        return LAB_UPLOAD_FAULT;
    }
    if (injected(state, LAB_UPLOAD_STEP_END)) {
        discard_open(state);
        return LAB_UPLOAD_FAULT;
    }
    if (state->fail_enabled
        && state->fail_step == LAB_UPLOAD_STEP_SUBMIT) {
        state->submits++;
        state->faults++;
        discard_open(state);
        return LAB_UPLOAD_FAULT;
    }

    state->submits++;
    batch->seq = ++state->next_seq;
    batch->complete = false;
    batch->in_flight = true;
    state->inflight++;
    state->open = false;
    *id = slot;
    return LAB_UPLOAD_OK;
}

LabUploadResult lab_upload_complete(LabUpload *state, unsigned id) {
    if (!state) return LAB_UPLOAD_INVALID;
    LabUploadBatch *batch = inflight_batch(state, id);
    if (!batch) {
        state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    batch->complete = true;
    if (batch->seq > state->timeline) state->timeline = batch->seq;
    return LAB_UPLOAD_OK;
}

LabUploadResult lab_upload_poll(LabUpload *state, unsigned id, bool *done) {
    if (!state || !done) {
        if (state) state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    *done = false;
    LabUploadBatch *batch = inflight_batch(state, id);
    if (!batch) {
        state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    if (injected(state, LAB_UPLOAD_STEP_POLL)) return LAB_UPLOAD_FAULT;
    if (!batch->complete) return LAB_UPLOAD_OK;
    retire_batch(state, id);
    *done = true;
    return LAB_UPLOAD_OK;
}

LabUploadResult lab_upload_wait(LabUpload *state, unsigned id, bool *retired) {
    if (!state || !retired) {
        if (state) state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    *retired = false;
    LabUploadBatch *batch = inflight_batch(state, id);
    if (!batch) {
        state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    if (injected(state, LAB_UPLOAD_STEP_WAIT)) return LAB_UPLOAD_FAULT;
    retire_batch(state, id);
    *retired = true;
    return LAB_UPLOAD_OK;
}

LabUploadResult lab_upload_collect(LabUpload *state, uint64_t *destroyed) {
    if (!state || !destroyed) {
        if (state) state->rejected++;
        return LAB_UPLOAD_INVALID;
    }
    if (state->fail_enabled
        && state->fail_step == LAB_UPLOAD_STEP_TIMELINE) {
        // Model a driver that writes an output value before the query fails.
        *destroyed = 99;
        state->faults++;
        *destroyed = 0;
        return LAB_UPLOAD_FAULT;
    }
    unsigned keep = 0;
    unsigned removed = 0;
    for (unsigned i = 0; i < state->dead_count; ++i) {
        if (state->dead_seq[i] <= state->timeline) {
            removed++;
            state->destroyed++;
        } else {
            state->dead_seq[keep++] = state->dead_seq[i];
        }
    }
    state->dead_count = keep;
    *destroyed = removed;
    return LAB_UPLOAD_OK;
}
