#ifndef LAB_UPLOAD_LIFECYCLE_H
#define LAB_UPLOAD_LIFECYCLE_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for upload batch begin, recording, submission, retirement and
// reclamation, based on the PC runtime upload_failure_check.py pattern (MIT).
// It uses injected failures and synthetic batches. It is not a Vulkan upload
// path, a command buffer allocator, a staging implementation or a PS4 driver
// check.
enum {
    LAB_UPLOAD_MAX_BATCHES = 4,
    LAB_UPLOAD_MAX_DEAD = 4,
};

typedef enum {
    LAB_UPLOAD_OK,
    LAB_UPLOAD_INVALID,
    LAB_UPLOAD_FULL,
    LAB_UPLOAD_FAULT,
} LabUploadResult;

typedef enum {
    LAB_UPLOAD_STEP_NONE = 0,
    LAB_UPLOAD_STEP_RESET_CMD,
    LAB_UPLOAD_STEP_RESET_FENCE,
    LAB_UPLOAD_STEP_BEGIN,
    LAB_UPLOAD_STEP_FLUSH_ALLOC,
    LAB_UPLOAD_STEP_END,
    LAB_UPLOAD_STEP_SUBMIT,
    LAB_UPLOAD_STEP_POLL,
    LAB_UPLOAD_STEP_WAIT,
    LAB_UPLOAD_STEP_TIMELINE,
    LAB_UPLOAD_STEP_COUNT,
} LabUploadStep;

typedef struct {
    bool allocated;
    bool in_flight;
    bool complete;
    uint64_t seq;
    uint64_t staged_bytes;
} LabUploadBatch;

typedef struct {
    LabUploadBatch batches[LAB_UPLOAD_MAX_BATCHES];
    uint64_t dead_seq[LAB_UPLOAD_MAX_DEAD];
    unsigned dead_count;
    unsigned created;
    unsigned spare;
    unsigned inflight;
    bool open;
    unsigned open_id;
    uint64_t next_seq;
    uint64_t timeline;
    uint64_t completed_seq;
    unsigned begins;
    unsigned marks;
    unsigned submits;
    unsigned faults;
    unsigned freed;
    unsigned retired;
    unsigned destroyed;
    unsigned rejected;
    LabUploadStep fail_step;
    bool fail_enabled;
} LabUpload;

void lab_upload_init(LabUpload *state);

// Select one lifecycle step to fault, or clear fault injection with NONE.
LabUploadResult lab_upload_fail_step(LabUpload *state, LabUploadStep step,
    bool enable);

// Open one upload batch, reusing a spare batch slot when available. A failed
// begin leaves no open batch and consumes no slot.
LabUploadResult lab_upload_begin(LabUpload *state, unsigned *id);

// Record staged bytes into the open batch. Requires an open batch and a
// nonzero byte count.
LabUploadResult lab_upload_stage(LabUpload *state, uint64_t bytes);

// Flush the open batch. An injected failure at flush allocation, end or
// submit discards the open batch without entering the in-flight ring. A
// submit fault still counts the attempted submission.
LabUploadResult lab_upload_flush(LabUpload *state, unsigned *id);

// Mark an in-flight batch complete and advance the synthetic timeline.
LabUploadResult lab_upload_complete(LabUpload *state, unsigned id);

// Poll an in-flight batch. A pending batch stays in flight. A successful
// completion frees staging once, records the completed sequence and returns
// the batch to the spare pool. A poll fault leaves the batch in flight.
LabUploadResult lab_upload_poll(LabUpload *state, unsigned id, bool *done);

// Wait on an in-flight batch. A wait fault leaves the batch in flight.
// Otherwise the batch retires like a completed poll.
LabUploadResult lab_upload_wait(LabUpload *state, unsigned id, bool *retired);

// Destroy dead timeline entries at or below the timeline. A timeline query
// fault clears the returned count, leaves dead entries intact and destroys
// nothing.
LabUploadResult lab_upload_collect(LabUpload *state, uint64_t *destroyed);

#endif
