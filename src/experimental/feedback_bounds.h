#ifndef LAB_FEEDBACK_BOUNDS_H
#define LAB_FEEDBACK_BOUNDS_H

#include <stdint.h>

// Hosted model for conservative screen-space bounds of feedback draws, based
// on the PC runtime vk_feedback_bounds.h pattern (MIT). It uses synthetic mesh
// bytes, matrices and rectangles. It creates no Vulkan image, query or
// resource and does not qualify a driver, a GPU or console behavior.
enum {
    LAB_FB_MAX_RECTS = 16,
    LAB_FB_BLOCK_PIXELS = 8,
    LAB_FB_EDGE_PAD = 4,
    LAB_FB_MAX_DIM = 8192,
    LAB_FB_STRIDE_HALF = 6,
    LAB_FB_STRIDE_FLOAT = 12,
};

typedef struct {
    float lo[3];
    float hi[3];
} LabFbBox;

typedef struct {
    float left;
    float bottom;
    float right;
    float top;
} LabFbRect;

typedef struct {
    LabFbRect rect[LAB_FB_MAX_RECTS];
    unsigned n;
    uint32_t pass;
    uint64_t fence;
    uint64_t next_draw;
    uint64_t clears;
} LabFbBatch;

// Software binary16 to float conversion for the synthetic half-float stream.
float lab_fb_half_to_float(uint16_t bits);

// Bounds of tightly packed XYZ vertices with stride 6 (binary16) or 12
// (float32). The box includes the origin, so an out-of-range robust fetch
// stays inside it. Returns 0 for an unsupported stride, a short or misaligned
// size, or a non-finite or out-of-range component.
int lab_fb_mesh_bounds(LabFbBox *box, const void *data, uint32_t size,
    unsigned stride);

// Vertex limit for a stream with unused trailing allocation padding. It
// returns UINT32_MAX when the whole valid stream covers every fetch, a whole
// vertex count when only a short padded tail is dropped, or 0 when no safe
// prefix exists.
uint32_t lab_fb_vertex_limit(LabFbBox *box, const void *data, uint32_t size,
    unsigned stride);

// Exclusive upper bound of 16-bit indices. Every element, including restart
// markers, counts, so the bound can only reject a draw. Returns 0 for an empty
// or odd-byte buffer.
uint32_t lab_fb_index_end(const void *data, uint32_t size);

// Whether an index range with the given base and end fits under limit.
int lab_fb_within(uint32_t end, int32_t base, uint32_t limit);

// Transform a box by three matrix rows stored at m[4 * row]. Row `last` is
// used for the z component. Each interval is widened with an error term that
// bounds rounding. Returns 0 when a magnitude leaves the safe range.
int lab_fb_transform(LabFbBox *box, const float *m, unsigned last);

// Project a box through model, camera and the clip rows stored at camera + 28.
// It requires a positive clip W and rejects boxes behind the near plane, too
// deep for one depth range, or outside two half-screens from the centre. The
// rect adds four pixels for filtering and rasterization edge coverage.
int lab_fb_project(LabFbRect *rect, LabFbBox box, const float *model,
    const float *camera, uint32_t width, uint32_t height);

// Round a rect out to whole 8x8 blocks around the picture centre.
void lab_fb_blocks(LabFbRect *rect, uint32_t width, uint32_t height);

// Append one draw's rect to a barrier batch. A NULL rect is an unbounded draw
// and clears the batch. A draw shares the barrier only when its fence, pass,
// draw index and clear count continue the batch and its rect is disjoint from
// every earlier rect. It returns 1 when the barrier is shared.
int lab_fb_append(LabFbBatch *batch, const LabFbRect *rect, uint64_t fence,
    uint32_t pass, uint64_t draw, uint64_t clears);

#endif
