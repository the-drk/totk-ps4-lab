#include "upload_lifecycle.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "upload lifecycle contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabUpload state;
    unsigned id = 0;
    unsigned other = 0;
    bool flag = false;
    uint64_t bytes = 0;
    unsigned rejected = 0;
    const LabUploadStep flush_steps[3] = {
        LAB_UPLOAD_STEP_FLUSH_ALLOC,
        LAB_UPLOAD_STEP_END,
        LAB_UPLOAD_STEP_SUBMIT,
    };

    lab_upload_init(&state);
    CHECK(state.created == 0 && state.spare == 0 && state.inflight == 0
        && !state.open && state.fail_step == LAB_UPLOAD_STEP_NONE
        && !state.fail_enabled && state.dead_count == 0);

    CHECK(lab_upload_begin(NULL, &id) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_begin(&state, NULL) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_flush(NULL, &id) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_flush(&state, NULL) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_poll(NULL, 0, &flag) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_poll(&state, 0, NULL) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_collect(&state, NULL) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_fail_step(&state, LAB_UPLOAD_STEP_COUNT, true)
        == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_stage(&state, 64) == LAB_UPLOAD_INVALID);
    rejected++;

    const LabUploadStep begin_steps[3] = {
        LAB_UPLOAD_STEP_RESET_CMD,
        LAB_UPLOAD_STEP_RESET_FENCE,
        LAB_UPLOAD_STEP_BEGIN,
    };
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(lab_upload_fail_step(&state, begin_steps[i], true)
            == LAB_UPLOAD_OK);
        CHECK(lab_upload_begin(&state, &id) == LAB_UPLOAD_FAULT);
        CHECK(!state.open && state.created == 0 && state.spare == 0
            && state.begins == 0 && state.marks == 0 && state.inflight == 0);
        CHECK(lab_upload_fail_step(&state, begin_steps[i], false)
            == LAB_UPLOAD_OK);
    }
    CHECK(state.faults == 3);
    puts("PASS upload lifecycle begin failures leave no open batch");

    CHECK(lab_upload_begin(&state, &id) == LAB_UPLOAD_OK);
    CHECK(state.created == 1 && state.spare == 0 && state.open
        && state.open_id == id && state.begins == 1);
    CHECK(lab_upload_begin(&state, &other) == LAB_UPLOAD_INVALID);
    rejected++;
    CHECK(lab_upload_stage(&state, 64) == LAB_UPLOAD_OK
        && state.marks == 1);
    CHECK(lab_upload_stage(&state, 0) == LAB_UPLOAD_INVALID);
    rejected++;

    for (unsigned i = 0; i < 3; ++i) {
        if (!state.open) {
            CHECK(lab_upload_begin(&state, &id) == LAB_UPLOAD_OK);
            CHECK(lab_upload_stage(&state, 128) == LAB_UPLOAD_OK);
        }
        unsigned marks_before = state.marks;
        unsigned submits_before = state.submits;
        unsigned faults_before = state.faults;
        CHECK(lab_upload_fail_step(&state, flush_steps[i], true)
            == LAB_UPLOAD_OK);
        CHECK(lab_upload_flush(&state, &other) == LAB_UPLOAD_FAULT);
        CHECK(!state.open && state.inflight == 0 && state.marks == marks_before);
        CHECK(state.faults == faults_before + 1);
        CHECK(state.spare == 1 && state.created == 1);
        if (flush_steps[i] == LAB_UPLOAD_STEP_SUBMIT)
            CHECK(state.submits == submits_before + 1);
        else
            CHECK(state.submits == submits_before);
        CHECK(lab_upload_fail_step(&state, flush_steps[i], false)
            == LAB_UPLOAD_OK);
    }
    CHECK(state.begins == 3 && state.created == 1 && state.submits == 1);
    puts("PASS upload lifecycle flush failures discard the open batch");

    CHECK(lab_upload_begin(&state, &id) == LAB_UPLOAD_OK);
    CHECK(state.spare == 0 && state.created == 1 && state.begins == 4);
    CHECK(lab_upload_stage(&state, 256) == LAB_UPLOAD_OK);
    CHECK(lab_upload_flush(&state, &id) == LAB_UPLOAD_OK);
    CHECK(id == 0 && state.inflight == 1 && !state.open
        && state.submits == 2 && state.next_seq == 1
        && state.batches[0].seq == 1 && state.batches[0].in_flight
        && !state.batches[0].complete && state.batches[0].staged_bytes == 256);

    flag = true;
    CHECK(lab_upload_poll(&state, id, &flag) == LAB_UPLOAD_OK && !flag);
    CHECK(state.inflight == 1 && state.spare == 0 && state.freed == 0
        && state.retired == 0 && state.dead_count == 0);

    CHECK(lab_upload_fail_step(&state, LAB_UPLOAD_STEP_POLL, true)
        == LAB_UPLOAD_OK);
    flag = true;
    CHECK(lab_upload_poll(&state, id, &flag) == LAB_UPLOAD_FAULT && !flag);
    CHECK(state.inflight == 1 && state.spare == 0 && state.freed == 0
        && state.retired == 0 && state.dead_count == 0
        && state.faults == 7);
    CHECK(lab_upload_fail_step(&state, LAB_UPLOAD_STEP_POLL, false)
        == LAB_UPLOAD_OK);

    CHECK(lab_upload_fail_step(&state, LAB_UPLOAD_STEP_WAIT, true)
        == LAB_UPLOAD_OK);
    flag = true;
    CHECK(lab_upload_wait(&state, id, &flag) == LAB_UPLOAD_FAULT && !flag);
    CHECK(state.inflight == 1 && state.spare == 0 && state.freed == 0
        && state.retired == 0 && state.dead_count == 0
        && state.faults == 8);
    CHECK(lab_upload_fail_step(&state, LAB_UPLOAD_STEP_WAIT, false)
        == LAB_UPLOAD_OK);
    puts("PASS upload lifecycle pending and failed polls keep the batch alive");

    CHECK(lab_upload_complete(&state, id) == LAB_UPLOAD_OK);
    CHECK(state.timeline == 1 && state.batches[0].complete);
    flag = false;
    CHECK(lab_upload_poll(&state, id, &flag) == LAB_UPLOAD_OK && flag);
    CHECK(state.inflight == 0 && state.spare == 1 && state.freed == 1
        && state.retired == 1 && state.completed_seq == 1
        && state.dead_count == 1 && state.dead_seq[0] == 1);
    flag = true;
    CHECK(lab_upload_poll(&state, id, &flag) == LAB_UPLOAD_INVALID && !flag);
    rejected++;
    flag = true;
    CHECK(lab_upload_wait(&state, id, &flag) == LAB_UPLOAD_INVALID && !flag);
    rejected++;

    CHECK(lab_upload_fail_step(&state, LAB_UPLOAD_STEP_TIMELINE, true)
        == LAB_UPLOAD_OK);
    bytes = 77;
    CHECK(lab_upload_collect(&state, &bytes) == LAB_UPLOAD_FAULT);
    CHECK(bytes == 0 && state.dead_count == 1 && state.destroyed == 0
        && state.faults == 9);
    CHECK(lab_upload_fail_step(&state, LAB_UPLOAD_STEP_TIMELINE, false)
        == LAB_UPLOAD_OK);
    bytes = 77;
    CHECK(lab_upload_collect(&state, &bytes) == LAB_UPLOAD_OK);
    CHECK(bytes == 1 && state.dead_count == 0 && state.destroyed == 1);
    bytes = 77;
    CHECK(lab_upload_collect(&state, &bytes) == LAB_UPLOAD_OK);
    CHECK(bytes == 0 && state.destroyed == 1);
    puts("PASS upload lifecycle retirement frees staging once and timeline faults do not destroy");

    for (unsigned i = 0; i < LAB_UPLOAD_MAX_BATCHES; ++i) {
        CHECK(lab_upload_begin(&state, &id) == LAB_UPLOAD_OK);
        CHECK(lab_upload_stage(&state, 32) == LAB_UPLOAD_OK);
        CHECK(lab_upload_flush(&state, &id) == LAB_UPLOAD_OK);
    }
    CHECK(state.created == LAB_UPLOAD_MAX_BATCHES
        && state.inflight == LAB_UPLOAD_MAX_BATCHES && state.spare == 0);
    CHECK(lab_upload_begin(&state, &other) == LAB_UPLOAD_FULL);
    rejected++;
    flag = true;
    CHECK(lab_upload_poll(&state, 99, &flag) == LAB_UPLOAD_INVALID && !flag);
    rejected++;
    CHECK(lab_upload_complete(&state, 99) == LAB_UPLOAD_INVALID);
    rejected++;

    printf("PASS upload lifecycle contract: begins=%u marks=%u submits=%u "
        "faults=%u retired=%u freed=%u destroyed=%u rejected=%u\n",
        state.begins, state.marks, state.submits, state.faults, state.retired,
        state.freed, state.destroyed, rejected);
    return 0;
}
