#include "resident_writeback.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "resident writeback contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabWritebackQueue queue;
    LabWriteback storage[LAB_WRITEBACK_MAX_CAPACITY];
    CHECK(lab_writeback_init(&queue, storage, LAB_WRITEBACK_MAX_CAPACITY)
        == LAB_WRITEBACK_OK);

    uint8_t data[4098] = {0};
    LabWriteback a = {.src = data, .addr = 1024, .len = 32, .seq = 2};
    LabWriteback b = {.src = data + 16, .addr = 1040, .len = 32, .seq = 2};
    for (int i = 0; i < 2048; i++) {
        CHECK(lab_writeback_append_resident(&queue, &a) == LAB_WRITEBACK_OK);
        CHECK(lab_writeback_append_resident(&queue, &b) == LAB_WRITEBACK_OK);
    }
    CHECK(queue.count == 2 && queue.coalesced == 4094);
    CHECK(storage[0].addr == 1024 && storage[0].len == 32
        && storage[0].src == data);
    CHECK(storage[1].addr == 1040 && storage[1].len == 32
        && storage[1].src == data + 16);
    puts("PASS resident writeback overlaps stay ordered and exact repeats coalesce");

    // A new sequence appends the same range again.
    a.seq++;
    CHECK(lab_writeback_append_resident(&queue, &a) == LAB_WRITEBACK_OK);
    CHECK(queue.count == 3 && storage[2].seq == 3);
    // An old sequence no longer coalesces after a newer sequence.
    LabWriteback stale = {.src = data, .addr = 1024, .len = 32, .seq = 2};
    CHECK(lab_writeback_append_resident(&queue, &stale) == LAB_WRITEBACK_OK);
    CHECK(queue.count == 4 && storage[3].seq == 2);
    puts("PASS resident writeback sequence boundaries");

    // Non-resident appends keep every entry and preserve order.
    for (uint32_t i = 0; i < 4096; i++) {
        LabWriteback entry = {
            .src = data + i, .addr = 4096u + i, .len = 1, .seq = 4};
        CHECK(lab_writeback_append(&queue, &entry) == LAB_WRITEBACK_OK);
    }
    CHECK(queue.count == 4 + 4096);
    for (uint32_t i = 0; i < 4096; i++) {
        CHECK(storage[4 + i].src == data + i);
        CHECK(storage[4 + i].addr == 4096u + i);
        CHECK(storage[4 + i].len == 1 && storage[4 + i].seq == 4);
    }
    puts("PASS non-resident writebacks grow beyond the initial batch and keep order");

    // A full queue accepts an exact resident repeat but rejects new entries.
    LabWriteback small[2];
    LabWritebackQueue bounded;
    CHECK(lab_writeback_init(&bounded, small, 2) == LAB_WRITEBACK_OK);
    LabWriteback first = {.src = data, .addr = 16, .len = 8, .seq = 1};
    LabWriteback second = {.src = data + 8, .addr = 32, .len = 8, .seq = 1};
    CHECK(lab_writeback_append_resident(&bounded, &first) == LAB_WRITEBACK_OK);
    CHECK(lab_writeback_append_resident(&bounded, &second) == LAB_WRITEBACK_OK);
    CHECK(lab_writeback_append_resident(&bounded, &first) == LAB_WRITEBACK_OK);
    CHECK(bounded.count == 2 && bounded.coalesced == 1);
    LabWriteback third = {.src = data + 16, .addr = 48, .len = 8, .seq = 1};
    CHECK(lab_writeback_append_resident(&bounded, &third) == LAB_WRITEBACK_FULL);
    CHECK(lab_writeback_append(&bounded, &third) == LAB_WRITEBACK_FULL);
    CHECK(bounded.count == 2);

    unsigned rejected = 0;
    CHECK(lab_writeback_init(NULL, small, 2) == LAB_WRITEBACK_INVALID);
    CHECK(lab_writeback_init(&bounded, NULL, 2) == LAB_WRITEBACK_INVALID);
    CHECK(lab_writeback_init(&bounded, small, 0) == LAB_WRITEBACK_INVALID);
    CHECK(lab_writeback_init(&bounded, small, LAB_WRITEBACK_MAX_CAPACITY + 1)
        == LAB_WRITEBACK_INVALID);
    CHECK(lab_writeback_append_resident(NULL, &first) == LAB_WRITEBACK_INVALID);
    CHECK(lab_writeback_append_resident(&bounded, NULL) == LAB_WRITEBACK_INVALID);
    LabWriteback empty = {.src = data, .addr = 16, .len = 0, .seq = 1};
    CHECK(lab_writeback_append_resident(&bounded, &empty) == LAB_WRITEBACK_INVALID);
    CHECK(lab_writeback_append(&bounded, &empty) == LAB_WRITEBACK_INVALID);
    LabWriteback overflow = {.src = data, .addr = UINT64_MAX - 3, .len = 8, .seq = 1};
    CHECK(lab_writeback_append_resident(&bounded, &overflow) == LAB_WRITEBACK_INVALID);
    CHECK(lab_writeback_append(&bounded, &overflow) == LAB_WRITEBACK_INVALID);
    rejected += 10;
    puts("PASS resident writeback capacity and invalid-input rejections");

    printf("PASS resident writeback contract: count=%u coalesced=%u "
        "ordered=4099 rejected=%u\n", queue.count, queue.coalesced, rejected);
    return 0;
}
