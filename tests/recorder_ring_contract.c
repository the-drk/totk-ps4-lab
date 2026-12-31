#include "recorder_ring.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "recorder ring contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabRecorderRing ring;
    uint32_t sequence = 0;

    // A bounded ring of two slots reaches backpressure on the third handoff.
    lab_recorder_ring_init(&ring, 2);
    CHECK(ring.capacity == 2);
    CHECK(lab_recorder_ring_handoff(&ring, &sequence) == LAB_RECORDER_OK && sequence == 0);
    CHECK(lab_recorder_ring_handoff(&ring, &sequence) == LAB_RECORDER_OK && sequence == 1);
    CHECK(lab_recorder_ring_handoff(&ring, &sequence) == LAB_RECORDER_FULL
        && ring.backpressure == 1 && ring.handed_off == 2);
    puts("PASS recorder ring returns backpressure on a full ring");

    // The recorder claims queued frames in sequence order, one at a time.
    CHECK(lab_recorder_ring_next(&ring, &sequence) == LAB_RECORDER_OK && sequence == 0);
    CHECK(lab_recorder_ring_next(&ring, &sequence) == LAB_RECORDER_STATE
        && ring.order_refusals == 1);
    CHECK(lab_recorder_ring_submit(&ring, 1) == LAB_RECORDER_ORDER
        && ring.order_refusals == 2);
    CHECK(lab_recorder_ring_submit(&ring, 0) == LAB_RECORDER_OK);
    CHECK(lab_recorder_ring_next(&ring, &sequence) == LAB_RECORDER_OK && sequence == 1);
    CHECK(lab_recorder_ring_submit(&ring, 1) == LAB_RECORDER_OK);
    CHECK(lab_recorder_ring_next(&ring, &sequence) == LAB_RECORDER_EMPTY);
    CHECK(ring.submitted == 2 && ring.order_count == 2
        && ring.order[0] == 0 && ring.order[1] == 1);
    CHECK(lab_recorder_ring_drained(&ring));
    puts("PASS recorder ring processes queued frames in order");

    // Reuse is refused before the fence signals and before the recorder drains.
    CHECK(lab_recorder_ring_reuse(&ring, 0) == LAB_RECORDER_STATE
        && ring.reuse_refusals == 1);
    CHECK(lab_recorder_ring_complete_fence(&ring, 1) == LAB_RECORDER_OK);
    CHECK(lab_recorder_ring_complete_fence(&ring, 0) == LAB_RECORDER_OK);
    CHECK(lab_recorder_ring_complete_fence(&ring, 0) == LAB_RECORDER_STATE
        && ring.fence_refusals == 1);
    CHECK(lab_recorder_ring_reuse(&ring, 0) == LAB_RECORDER_OK && ring.reused == 1);
    CHECK(lab_recorder_ring_handoff(&ring, &sequence) == LAB_RECORDER_OK && sequence == 2);
    CHECK(!lab_recorder_ring_drained(&ring));
    CHECK(lab_recorder_ring_reuse(&ring, 1) == LAB_RECORDER_STATE
        && ring.reuse_refusals == 2);
    CHECK(lab_recorder_ring_complete_fence(&ring, 0) == LAB_RECORDER_STATE
        && ring.fence_refusals == 2);
    CHECK(lab_recorder_ring_next(&ring, &sequence) == LAB_RECORDER_OK && sequence == 2);
    CHECK(lab_recorder_ring_submit(&ring, 2) == LAB_RECORDER_OK);
    CHECK(lab_recorder_ring_drained(&ring));
    CHECK(lab_recorder_ring_reuse(&ring, 1) == LAB_RECORDER_OK && ring.reused == 2);
    CHECK(lab_recorder_ring_complete_fence(&ring, 2) == LAB_RECORDER_OK);
    CHECK(lab_recorder_ring_reuse(&ring, 2) == LAB_RECORDER_OK && ring.reused == 3);
    CHECK(ring.order_count == 3 && ring.order[2] == 2 && ring.fences == 3);
    puts("PASS recorder ring reuses a slot only after fence and drain");

    // Fill the full four-slot bound, then retire every slot after one drain.
    lab_recorder_ring_init(&ring, LAB_RECORDER_RING_SLOTS);
    uint32_t frames[LAB_RECORDER_RING_SLOTS];
    for (unsigned i = 0; i < LAB_RECORDER_RING_SLOTS; ++i) {
        CHECK(lab_recorder_ring_handoff(&ring, &frames[i]) == LAB_RECORDER_OK
            && frames[i] == i);
    }
    CHECK(lab_recorder_ring_handoff(&ring, &sequence) == LAB_RECORDER_FULL
        && ring.backpressure == 1);
    for (unsigned i = 0; i < LAB_RECORDER_RING_SLOTS; ++i) {
        CHECK(lab_recorder_ring_next(&ring, &sequence) == LAB_RECORDER_OK
            && sequence == frames[i]);
        CHECK(lab_recorder_ring_submit(&ring, frames[i]) == LAB_RECORDER_OK);
    }
    CHECK(lab_recorder_ring_drained(&ring));
    for (unsigned i = 0; i < LAB_RECORDER_RING_SLOTS; ++i)
        CHECK(lab_recorder_ring_complete_fence(&ring, frames[i]) == LAB_RECORDER_OK);
    for (unsigned i = 0; i < LAB_RECORDER_RING_SLOTS; ++i)
        CHECK(lab_recorder_ring_reuse(&ring, frames[i]) == LAB_RECORDER_OK);
    CHECK(ring.reused == LAB_RECORDER_RING_SLOTS && ring.submitted == 0
        && ring.handed_off == LAB_RECORDER_RING_SLOTS);
    printf("PASS recorder ring contract: capacity=%u frames=%u backpressure=%llu "
        "fence_reused=%llu\n", (unsigned)LAB_RECORDER_RING_SLOTS,
        (unsigned)LAB_RECORDER_RING_SLOTS, (unsigned long long)ring.backpressure,
        (unsigned long long)ring.reused);
    return 0;
}
