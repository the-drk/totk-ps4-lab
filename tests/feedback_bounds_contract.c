#include "feedback_bounds.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "feedback bounds contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static void identity4(float m[16]) {
    memset(m, 0, sizeof(float) * 16);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void translation4(float m[16], float x, float y, float z) {
    identity4(m);
    m[3] = x;
    m[7] = y;
    m[11] = z;
}

int main(void) {
    LabFbBox box;
    LabFbRect rect;
    LabFbBatch batch;
    unsigned rejected = 0;
    unsigned appends = 0;
    unsigned shared = 0;

    // Binary16 decoding, including subnormal, infinity and NaN patterns.
    CHECK(lab_fb_half_to_float(0x3c00) == 1.0f);
    CHECK(lab_fb_half_to_float(0xbc00) == -1.0f);
    CHECK(lab_fb_half_to_float(0x0000) == 0.0f);
    CHECK(lab_fb_half_to_float(0x8000) == 0.0f);
    CHECK(lab_fb_half_to_float(0x0001) == 1.0f / 16777216.0f);
    CHECK(lab_fb_half_to_float(0x7bff) == 65504.0f);
    CHECK(isinf(lab_fb_half_to_float(0x7c00)));
    CHECK(isinf(lab_fb_half_to_float(0xfc00))
        && lab_fb_half_to_float(0xfc00) < 0.0f);
    CHECK(isnan(lab_fb_half_to_float(0x7e00)));

    // Mesh bounds for float and binary16 streams include the origin.
    const float floats[12] = { 1, -2, 3, -4, 5, -6, 2, 0, 9, 7, -1, 0 };
    CHECK(lab_fb_mesh_bounds(&box, floats, sizeof(floats),
        LAB_FB_STRIDE_FLOAT) == 1);
    CHECK(box.lo[0] == -4 && box.hi[0] == 7);
    CHECK(box.lo[1] == -2 && box.hi[1] == 5);
    CHECK(box.lo[2] == -6 && box.hi[2] == 9);
    const uint16_t halves[6] = { 0x3c00, 0x4000, 0x4200,
        0xbc00, 0x3800, 0x4400 };
    CHECK(lab_fb_mesh_bounds(&box, halves, sizeof(halves),
        LAB_FB_STRIDE_HALF) == 1);
    CHECK(box.lo[0] == -1.0f && box.hi[0] == 1.0f);
    CHECK(box.lo[1] == 0.0f && box.hi[1] == 2.0f);
    CHECK(box.lo[2] == 0.0f && box.hi[2] == 4.0f);
    CHECK(lab_fb_mesh_bounds(&box, floats, sizeof(floats), 8) == 0);
    rejected++;
    CHECK(lab_fb_mesh_bounds(&box, floats, 4, LAB_FB_STRIDE_FLOAT) == 0);
    rejected++;
    CHECK(lab_fb_mesh_bounds(&box, floats, 14, LAB_FB_STRIDE_FLOAT) == 0);
    rejected++;
    const float bad_nan[3] = { 1, NAN, 2 };
    CHECK(lab_fb_mesh_bounds(&box, bad_nan, sizeof(bad_nan),
        LAB_FB_STRIDE_FLOAT) == 0);
    rejected++;
    const float bad_big[3] = { 1, 2e7f, 3 };
    CHECK(lab_fb_mesh_bounds(&box, bad_big, sizeof(bad_big),
        LAB_FB_STRIDE_FLOAT) == 0);
    rejected++;

    // Trailing allocation padding: a short unusable tail drops whole vertices.
    const float verts[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    CHECK(lab_fb_vertex_limit(&box, verts, sizeof(verts),
        LAB_FB_STRIDE_FLOAT) == UINT32_MAX);
    CHECK(box.lo[2] == 0.0f && box.hi[2] == 9.0f);
    const float padded[11] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 2e7f, 3e7f };
    CHECK(lab_fb_vertex_limit(&box, padded, sizeof(padded),
        LAB_FB_STRIDE_FLOAT) == 3);
    CHECK(box.hi[0] == 7 && box.hi[1] == 8 && box.hi[2] == 9);
    const uint16_t half_padded[8] = { 0x3c00, 0x4000, 0x4200,
        0xbc00, 0xc000, 0xc200, 0x7c00, 0x7c00 };
    CHECK(lab_fb_vertex_limit(&box, half_padded, sizeof(half_padded),
        LAB_FB_STRIDE_HALF) == 2);
    CHECK(box.lo[0] == -1.0f && box.hi[2] == 3.0f);
    CHECK(lab_fb_vertex_limit(&box, padded, sizeof(padded), 8) == 0);
    rejected++;
    const float long_padding[15] = { 1, 2, 3, 4, 5, 6, 7, 8, 9,
        2e7f, 2e7f, 2e7f, 2e7f, 2e7f, 2e7f };
    CHECK(lab_fb_vertex_limit(&box, long_padding, sizeof(long_padding),
        LAB_FB_STRIDE_FLOAT) == 0);
    rejected++;

    // Index range end counts every 16-bit element.
    const uint16_t indices[3] = { 4, 1, 7 };
    CHECK(lab_fb_index_end(indices, sizeof(indices)) == 8);
    const uint16_t restarts[2] = { 0xffffu, 0 };
    CHECK(lab_fb_index_end(restarts, sizeof(restarts)) == 65536u);
    CHECK(lab_fb_index_end(indices, 0) == 0);
    rejected++;
    CHECK(lab_fb_index_end(indices, 3) == 0);
    rejected++;
    CHECK(lab_fb_within(8, 0, 9));
    CHECK(lab_fb_within(65536u, 0, 65536u));
    CHECK(!lab_fb_within(8, -1, 100));
    rejected++;
    CHECK(!lab_fb_within(0, 0, 100));
    rejected++;
    CHECK(!lab_fb_within(8, 5, 10));
    rejected++;
    CHECK(!lab_fb_within(4, 0x7fffffff, 0x80000000u));
    rejected++;

    // Affine box transform: identity preserves, known rows move, huge rejects.
    float m[16];
    identity4(m);
    box.lo[0] = 0; box.lo[1] = 0; box.lo[2] = 0;
    box.hi[0] = 1; box.hi[1] = 2; box.hi[2] = 3;
    LabFbBox start = box;
    CHECK(lab_fb_transform(&box, m, 2) == 1);
    CHECK(box.lo[0] <= start.lo[0] && box.hi[0] >= start.hi[0]);
    CHECK(box.lo[1] <= start.lo[1] && box.hi[1] >= start.hi[1]);
    CHECK(box.lo[2] <= start.lo[2] && box.hi[2] >= start.hi[2]);
    CHECK(fabsf(box.hi[0] - 1.0f) < 0.01f && fabsf(box.hi[2] - 3.0f) < 0.01f);
    translation4(m, 100, 0, 0);
    CHECK(lab_fb_transform(&box, m, 2) == 1);
    CHECK(fabsf(box.lo[0] - 100.0f) < 0.01f
        && fabsf(box.hi[0] - 101.0f) < 0.01f);
    CHECK(fabsf(box.hi[1] - 2.0f) < 0.01f && fabsf(box.hi[2] - 3.0f) < 0.01f);
    identity4(m);
    m[0] = 0; m[1] = 1; m[4] = -1; m[5] = 0;
    box.lo[0] = 1; box.lo[1] = 0; box.lo[2] = 0;
    box.hi[0] = 2; box.hi[1] = 1; box.hi[2] = 1;
    CHECK(lab_fb_transform(&box, m, 2) == 1);
    CHECK(fabsf(box.lo[0] - 0.0f) < 0.01f && fabsf(box.hi[0] - 1.0f) < 0.01f);
    CHECK(fabsf(box.lo[1] + 2.0f) < 0.01f
        && fabsf(box.hi[1] + 1.0f) < 0.01f);
    identity4(m);
    m[0] = 2e15f;
    CHECK(lab_fb_transform(&box, m, 2) == 0);
    rejected++;
    identity4(m);
    m[0] = NAN;
    CHECK(lab_fb_transform(&box, m, 2) == 0);
    rejected++;

    // Projection with identity model and camera, clip rows in camera 7, 8, 10.
    float model[16], camera[44];
    identity4(model);
    memset(camera, 0, sizeof(camera));
    camera[0] = camera[5] = camera[10] = 1.0f;
    camera[28] = 1.0f;
    camera[33] = 1.0f;
    camera[42] = 1.0f;
    box.lo[0] = -10; box.lo[1] = -10; box.lo[2] = 10;
    box.hi[0] = 10; box.hi[1] = 10; box.hi[2] = 16;
    CHECK(lab_fb_project(&rect, box, model, camera, 640, 480) == 1);
    CHECK(rect.left < -320.0f && rect.left > -330.0f);
    CHECK(rect.right > 200.0f && rect.right < 210.0f);
    CHECK(rect.bottom < -240.0f && rect.bottom > -250.0f);
    CHECK(rect.top > 150.0f && rect.top < 160.0f);
    LabFbBox bad = box;
    bad.lo[0] = -100; bad.hi[0] = 100;
    CHECK(lab_fb_project(&rect, bad, model, camera, 640, 480) == 0);
    rejected++;
    bad = box;
    bad.lo[2] = 2; bad.hi[0] = 10;
    CHECK(lab_fb_project(&rect, bad, model, camera, 640, 480) == 0);
    rejected++;
    bad = box;
    bad.hi[2] = 25;
    CHECK(lab_fb_project(&rect, bad, model, camera, 640, 480) == 0);
    rejected++;
    CHECK(lab_fb_project(&rect, box, model, camera, 0, 480) == 0);
    rejected++;
    CHECK(lab_fb_project(&rect, box, model, camera, 8193, 480) == 0);
    rejected++;
    float bad_model[16];
    identity4(bad_model);
    bad_model[0] = NAN;
    CHECK(lab_fb_project(&rect, box, bad_model, camera, 640, 480) == 0);
    rejected++;

    // Block rounding around the picture centre.
    rect = (LabFbRect){ -12, -9, 13, 10 };
    lab_fb_blocks(&rect, 640, 360);
    CHECK(rect.left == -16.0f && rect.right == 16.0f);
    CHECK(rect.bottom == -12.0f && rect.top == 12.0f);

    // Barrier batch rules: immediate continuation, disjointness and resets.
    memset(&batch, 0, sizeof(batch));
    LabFbRect r1 = { -16, -12, 16, 12 };
    LabFbRect r2 = { 20, 0, 30, 10 };
    CHECK(lab_fb_append(&batch, &r1, 1, 2, 10, 0) == 0);
    appends++;
    CHECK(batch.n == 1 && batch.next_draw == 11);
    CHECK(lab_fb_append(&batch, &r2, 1, 2, 11, 0) == 1);
    appends++; shared++;
    CHECK(batch.n == 2 && batch.next_draw == 12);
    CHECK(lab_fb_append(&batch, &r1, 1, 2, 12, 0) == 0);
    appends++;
    CHECK(batch.n == 1 && batch.next_draw == 13);
    CHECK(lab_fb_append(&batch, &r2, 1, 2, 13, 0) == 1);
    appends++; shared++;
    CHECK(batch.n == 2 && batch.next_draw == 14);
    CHECK(lab_fb_append(&batch, &r1, 1, 3, 14, 0) == 0);
    appends++;
    CHECK(batch.n == 1 && batch.next_draw == 15);
    CHECK(lab_fb_append(&batch, &r2, 1, 3, 15, 0) == 1);
    appends++; shared++;
    CHECK(lab_fb_append(&batch, &r1, 2, 3, 16, 0) == 0);
    appends++;
    CHECK(batch.n == 1 && batch.next_draw == 17);
    CHECK(lab_fb_append(&batch, &r2, 2, 3, 17, 0) == 1);
    appends++; shared++;
    CHECK(lab_fb_append(&batch, &r1, 2, 3, 18, 1) == 0);
    appends++;
    CHECK(batch.n == 1 && batch.next_draw == 19);
    CHECK(lab_fb_append(&batch, &r2, 2, 3, 19, 1) == 1);
    appends++; shared++;
    CHECK(lab_fb_append(&batch, &r1, 2, 3, 21, 1) == 0);
    appends++;
    CHECK(batch.n == 1 && batch.next_draw == 22);
    CHECK(lab_fb_append(&batch, NULL, 2, 3, 22, 1) == 0);
    appends++;
    CHECK(batch.n == 0);
    for (unsigned i = 0; i < LAB_FB_MAX_RECTS; ++i) {
        LabFbRect tile = { (float)i * 10.0f, 0.0f,
            (float)i * 10.0f + 5.0f, 5.0f };
        CHECK(lab_fb_append(&batch, &tile, 5, 1, 100 + i, 2)
            == (i ? 1 : 0));
        appends++;
        if (i) shared++;
        CHECK(batch.n == i + 1);
    }
    LabFbRect extra = { 200, 0, 205, 5 };
    CHECK(lab_fb_append(&batch, &extra, 5, 1, 116, 2) == 0);
    appends++;
    CHECK(batch.n == 1 && batch.next_draw == 117);

    printf("PASS feedback bounds contract: decoded=9 bounds=2 limits=3 "
        "indices=2 within=2 transforms=3 projections=1 blocks=1 appends=%u "
        "shared=%u rejected=%u\n", appends, shared, rejected);
    return 0;
}
