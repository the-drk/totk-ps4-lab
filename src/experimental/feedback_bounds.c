#include "feedback_bounds.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

float lab_fb_half_to_float(uint16_t bits) {
    uint32_t sign = (uint32_t)(bits >> 15) << 31;
    uint32_t exp = (bits >> 10) & 31u;
    uint32_t mant = bits & 1023u;
    if (exp == 0) {
        if (!mant) return 0.0f;
        return (sign ? -1.0f : 1.0f) * (float)mant * (1.0f / 16777216.0f);
    }
    uint32_t word = exp == 31
        ? (sign | (255u << 23) | (mant << 13))
        : (sign | ((exp + 112u) << 23) | (mant << 13));
    float out;
    memcpy(&out, &word, sizeof(out));
    return out;
}

static int box_value_ok(float value) {
    return fabsf(value) < 1.e7f;
}

int lab_fb_mesh_bounds(LabFbBox *box, const void *data, uint32_t size,
    unsigned stride) {
    if (!box || !data) return 0;
    if (stride != LAB_FB_STRIDE_HALF && stride != LAB_FB_STRIDE_FLOAT) return 0;
    unsigned step = stride / 3;
    if (size < stride || size % step) return 0;
    LabFbBox out;
    memset(&out, 0, sizeof(out));
    for (uint32_t offset = 0; offset < size; offset += step) {
        const uint8_t *p = (const uint8_t *)data + offset;
        float value;
        if (step == 2) {
            uint16_t half;
            memcpy(&half, p, sizeof(half));
            value = lab_fb_half_to_float(half);
        } else {
            memcpy(&value, p, sizeof(value));
        }
        if (!box_value_ok(value)) return 0;
        unsigned axis = (offset / step) % 3;
        if (value < out.lo[axis]) out.lo[axis] = value;
        if (value > out.hi[axis]) out.hi[axis] = value;
    }
    *box = out;
    return 1;
}

uint32_t lab_fb_vertex_limit(LabFbBox *box, const void *data, uint32_t size,
    unsigned stride) {
    if (lab_fb_mesh_bounds(box, data, size, stride)) return UINT32_MAX;
    if (!box || !data) return 0;
    if (stride != LAB_FB_STRIDE_HALF && stride != LAB_FB_STRIDE_FLOAT) return 0;
    unsigned step = stride / 3;
    if (size < stride || size % step) return 0;
    for (uint32_t n = (size - 1) / stride * stride; n;
         n -= stride) {
        if (size - n >= stride + 8) break;
        if (lab_fb_mesh_bounds(box, data, n, stride)) return n / stride;
    }
    return 0;
}

uint32_t lab_fb_index_end(const void *data, uint32_t size) {
    if (!data || !size || (size & 1u)) return 0;
    uint16_t top = 0;
    for (uint32_t offset = 0; offset < size; offset += 2) {
        uint16_t index;
        memcpy(&index, (const uint8_t *)data + offset, sizeof(index));
        if (index > top) top = index;
    }
    return (uint32_t)top + 1u;
}

int lab_fb_within(uint32_t end, int32_t base, uint32_t limit) {
    return base >= 0 && end != 0 && (uint64_t)base + end <= limit;
}

int lab_fb_transform(LabFbBox *box, const float *m, unsigned last) {
    if (!box || !m) return 0;
    float center[3], extent[3];
    for (unsigned i = 0; i < 3; ++i) {
        center[i] = (box->hi[i] + box->lo[i]) * 0.5f;
        extent[i] = (box->hi[i] - box->lo[i]) * 0.5f;
    }
    for (unsigned i = 0; i < 3; ++i) {
        const float *row = m + 4 * (i == 2 ? last : i);
        float x = center[0] * row[0];
        float y = center[1] * row[1];
        float z = center[2] * row[2];
        float mid = x + y + z + row[3];
        float rad = extent[0] * fabsf(row[0]) + extent[1] * fabsf(row[1])
            + extent[2] * fabsf(row[2]);
        float mag = fabsf(x) + fabsf(y) + fabsf(z) + fabsf(row[3]) + rad;
        if (!(mag < 1.e15f)) return 0;
        rad += (1.0f + mag) * 0.00001f;
        box->lo[i] = mid - rad;
        box->hi[i] = mid + rad;
    }
    return 1;
}

int lab_fb_project(LabFbRect *rect, LabFbBox box, const float *model,
    const float *camera, uint32_t width, uint32_t height) {
    if (!rect || !model || !camera) return 0;
    if (!width || !height || width > LAB_FB_MAX_DIM || height > LAB_FB_MAX_DIM)
        return 0;
    if (!lab_fb_transform(&box, model, 2)) return 0;
    if (!lab_fb_transform(&box, camera, 2)) return 0;
    if (!lab_fb_transform(&box, camera + 28, 3)) return 0;
    if (!(box.lo[2] > 4.0f && box.hi[2] <= box.lo[2] * 2.0f)) return 0;
    float near_inv = 1.0f / box.lo[2];
    float far_inv = 1.0f / box.hi[2];
    for (unsigned i = 0; i < 2; ++i) {
        box.lo[i] *= box.lo[i] < 0 ? near_inv : far_inv;
        box.hi[i] *= box.hi[i] > 0 ? far_inv : near_inv;
        if (!(box.lo[i] > -2.0f && box.hi[i] < 2.0f && box.lo[i] < 1.0f
                && box.hi[i] > -1.0f))
            return 0;
    }
    float cx = width * 0.5f, cy = height * 0.5f;
    rect->left = box.lo[0] * cx - LAB_FB_EDGE_PAD;
    rect->bottom = box.lo[1] * cy - LAB_FB_EDGE_PAD;
    rect->right = box.hi[0] * cx + LAB_FB_EDGE_PAD;
    rect->top = box.hi[1] * cy + LAB_FB_EDGE_PAD;
    return 1;
}

void lab_fb_blocks(LabFbRect *rect, uint32_t width, uint32_t height) {
    if (!rect) return;
    float cx = width * 0.5f, cy = height * 0.5f;
    float pad = (float)LAB_FB_BLOCK_PIXELS;
    LabFbRect out;
    out.left = floorf((cx + rect->left) / pad) * pad - cx;
    out.bottom = cy - ceilf((cy - rect->bottom) / pad) * pad;
    out.right = ceilf((cx + rect->right) / pad) * pad - cx;
    out.top = cy - floorf((cy - rect->top) / pad) * pad;
    *rect = out;
}

static int rect_disjoint(const LabFbRect *a, const LabFbRect *b) {
    return a->left > b->right || b->left > a->right
        || a->bottom > b->top || b->bottom > a->top;
}

int lab_fb_append(LabFbBatch *batch, const LabFbRect *rect, uint64_t fence,
    uint32_t pass, uint64_t draw, uint64_t clears) {
    if (!batch) return 0;
    if (!rect) {
        batch->n = 0;
        return 0;
    }
    int share = batch->n > 0 && batch->n < LAB_FB_MAX_RECTS
        && batch->fence == fence && batch->pass == pass
        && batch->next_draw == draw && batch->clears == clears;
    for (unsigned i = 0; share && i < batch->n; ++i)
        if (!rect_disjoint(&batch->rect[i], rect)) share = 0;
    if (!share) batch->n = 0;
    batch->rect[batch->n++] = *rect;
    batch->fence = fence;
    batch->pass = pass;
    batch->next_draw = draw + 1u;
    batch->clears = clears;
    return share;
}
