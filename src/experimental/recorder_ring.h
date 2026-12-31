#ifndef LAB_RECORDER_RING_H
#define LAB_RECORDER_RING_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for a bounded producer/recorder handoff. The recorder owns the
// active command pool, descriptor pools and queue. The producer hands frames
// through a bounded ring. A slot is reusable only after the recorder drained
// its queued and recording work and the slot's GPU fence signaled.
enum {
    LAB_RECORDER_RING_SLOTS = 4,
    LAB_RECORDER_ORDER_LOG = 16,
};

typedef enum {
    LAB_RECORDER_OK,
    LAB_RECORDER_FULL,  // bounded ring has no reusable slot (backpressure)
    LAB_RECORDER_EMPTY, // recorder has no queued frame
    LAB_RECORDER_ORDER, // recorder or submission sequence is wrong
    LAB_RECORDER_STATE, // operation is invalid in the current slot state
} LabRecorderResult;

typedef enum {
    LAB_RECORDER_SLOT_FREE,
    LAB_RECORDER_SLOT_QUEUED,
    LAB_RECORDER_SLOT_RECORDING,
    LAB_RECORDER_SLOT_SUBMITTED,
    LAB_RECORDER_SLOT_SIGNALED,
} LabRecorderSlotState;

typedef struct {
    LabRecorderSlotState state;
    uint32_t sequence;
} LabRecorderSlot;

typedef struct {
    unsigned capacity;
    LabRecorderSlot slots[LAB_RECORDER_RING_SLOTS];
    uint32_t next_sequence;
    bool recording;
    uint32_t recording_sequence;
    uint32_t order[LAB_RECORDER_ORDER_LOG];
    unsigned order_count;
    unsigned queued, submitted, signaled;
    uint64_t handed_off, backpressure, submitted_total, fences, reused;
    uint64_t fence_refusals, reuse_refusals, order_refusals;
} LabRecorderRing;

void lab_recorder_ring_init(LabRecorderRing *ring, unsigned capacity);

// True when the recorder has no queued or active recording command work.
bool lab_recorder_ring_drained(const LabRecorderRing *ring);

// Producer handoff. Returns LAB_RECORDER_FULL without changing the ring when
// the bounded ring has no reusable slot.
LabRecorderResult lab_recorder_ring_handoff(LabRecorderRing *ring, uint32_t *sequence);

// Recorder claim of the oldest queued frame. Only one frame records at a time.
LabRecorderResult lab_recorder_ring_next(LabRecorderRing *ring, uint32_t *sequence);

// Mark the active recording as submitted under its GPU fence.
LabRecorderResult lab_recorder_ring_submit(LabRecorderRing *ring, uint32_t sequence);

// Mark a submitted slot's GPU fence as signaled.
LabRecorderResult lab_recorder_ring_complete_fence(LabRecorderRing *ring,
    uint32_t sequence);

// Return a signaled slot to the producer. Refused while the recorder has
// queued or active recording work, or before the slot's fence signaled.
LabRecorderResult lab_recorder_ring_reuse(LabRecorderRing *ring, uint32_t sequence);

#endif
