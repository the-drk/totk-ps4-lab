#include "recorder_ring.h"

#include <string.h>

void lab_recorder_ring_init(LabRecorderRing *ring, unsigned capacity) {
    memset(ring, 0, sizeof(*ring));
    if (capacity < 1) capacity = 1;
    if (capacity > LAB_RECORDER_RING_SLOTS) capacity = LAB_RECORDER_RING_SLOTS;
    ring->capacity = capacity;
    for (unsigned i = 0; i < LAB_RECORDER_RING_SLOTS; ++i) {
        ring->slots[i].state = LAB_RECORDER_SLOT_FREE;
        ring->slots[i].sequence = UINT32_MAX;
    }
}

bool lab_recorder_ring_drained(const LabRecorderRing *ring) {
    return !ring->recording && ring->queued == 0;
}

LabRecorderResult lab_recorder_ring_handoff(LabRecorderRing *ring, uint32_t *sequence) {
    if (!ring || !sequence || !ring->capacity) return LAB_RECORDER_STATE;
    LabRecorderSlot *slot = &ring->slots[ring->next_sequence % ring->capacity];
    if (slot->state != LAB_RECORDER_SLOT_FREE) {
        ++ring->backpressure;
        return LAB_RECORDER_FULL;
    }
    slot->state = LAB_RECORDER_SLOT_QUEUED;
    slot->sequence = ring->next_sequence;
    *sequence = ring->next_sequence++;
    ++ring->queued;
    ++ring->handed_off;
    return LAB_RECORDER_OK;
}

LabRecorderResult lab_recorder_ring_next(LabRecorderRing *ring, uint32_t *sequence) {
    if (!ring || !sequence || !ring->capacity) return LAB_RECORDER_STATE;
    if (ring->recording) {
        ++ring->order_refusals;
        return LAB_RECORDER_STATE;
    }
    int chosen = -1;
    for (unsigned i = 0; i < ring->capacity; ++i) {
        const LabRecorderSlot *slot = &ring->slots[i];
        if (slot->state != LAB_RECORDER_SLOT_QUEUED) continue;
        if (chosen < 0 || slot->sequence < ring->slots[chosen].sequence) chosen = (int)i;
    }
    if (chosen < 0) return LAB_RECORDER_EMPTY;
    LabRecorderSlot *slot = &ring->slots[chosen];
    slot->state = LAB_RECORDER_SLOT_RECORDING;
    ring->recording = true;
    ring->recording_sequence = slot->sequence;
    --ring->queued;
    *sequence = slot->sequence;
    return LAB_RECORDER_OK;
}

LabRecorderResult lab_recorder_ring_submit(LabRecorderRing *ring, uint32_t sequence) {
    if (!ring || !ring->capacity) return LAB_RECORDER_STATE;
    if (!ring->recording || ring->recording_sequence != sequence) {
        ++ring->order_refusals;
        return LAB_RECORDER_ORDER;
    }
    LabRecorderSlot *slot = &ring->slots[sequence % ring->capacity];
    if (slot->state != LAB_RECORDER_SLOT_RECORDING || slot->sequence != sequence) {
        ++ring->order_refusals;
        return LAB_RECORDER_ORDER;
    }
    slot->state = LAB_RECORDER_SLOT_SUBMITTED;
    ring->recording = false;
    ++ring->submitted;
    ++ring->submitted_total;
    if (ring->order_count < LAB_RECORDER_ORDER_LOG)
        ring->order[ring->order_count++] = sequence;
    return LAB_RECORDER_OK;
}

LabRecorderResult lab_recorder_ring_complete_fence(LabRecorderRing *ring,
    uint32_t sequence) {
    if (!ring || !ring->capacity) return LAB_RECORDER_STATE;
    LabRecorderSlot *slot = &ring->slots[sequence % ring->capacity];
    if (slot->state != LAB_RECORDER_SLOT_SUBMITTED || slot->sequence != sequence) {
        ++ring->fence_refusals;
        return LAB_RECORDER_STATE;
    }
    slot->state = LAB_RECORDER_SLOT_SIGNALED;
    --ring->submitted;
    ++ring->signaled;
    ++ring->fences;
    return LAB_RECORDER_OK;
}

LabRecorderResult lab_recorder_ring_reuse(LabRecorderRing *ring, uint32_t sequence) {
    if (!ring || !ring->capacity) return LAB_RECORDER_STATE;
    LabRecorderSlot *slot = &ring->slots[sequence % ring->capacity];
    if (!lab_recorder_ring_drained(ring)
        || slot->state != LAB_RECORDER_SLOT_SIGNALED || slot->sequence != sequence) {
        ++ring->reuse_refusals;
        return LAB_RECORDER_STATE;
    }
    slot->state = LAB_RECORDER_SLOT_FREE;
    slot->sequence = UINT32_MAX;
    --ring->signaled;
    ++ring->reused;
    return LAB_RECORDER_OK;
}
