#ifndef LAB_FEEDBACK_SPLIT_H
#define LAB_FEEDBACK_SPLIT_H

#include <stddef.h>
#include <stdint.h>

// Hosted model for splitting overlapping feedback pieces and layering them.
// It follows the PC runtime vk_feedback_split.h pattern (MIT) with original
// synthetic index, position and triangle data. It creates no Vulkan object
// and does not qualify a driver, a GPU or console rendering.
enum {
    LAB_FS_MAX_LAYERS = 1024,
    LAB_FS_MAX_TRIS = 65536,
    LAB_FS_GRID_CELLS = 32768,
    LAB_FS_GRID_THRESHOLD = 256,
    LAB_FS_OVERFLOW_CELLS = 27,
    LAB_FS_EPS_DIV = 2048,
    LAB_FS_NEAR_DIV = 256,
    LAB_FS_SURFACE_TESTS = 1u << 20,
};

enum {
    LAB_FS_POS_F32 = 1,
    LAB_FS_POS_F16 = 2,
    LAB_FS_POS_U16 = 3,
    LAB_FS_POS_I16 = 4,
};

typedef struct {
    uint32_t *ix;
    uint32_t ix_cap;
    uint32_t *par;
    uint32_t *tri;
    uint32_t uf_cap;
    uint32_t *key;
    uint32_t *node;
    uint32_t hash_cap;
    uint32_t *run_end;
    uint32_t *run_comp;
    uint32_t *run_layer;
    uint32_t *run_stamp;
    float (*box)[6];
    uint32_t run_cap;
    float (*tri_pos)[3][3];
    float (*tri_nrm)[3];
    uint32_t tri_cap;
    uint32_t *g_run;
    uint32_t *g_next;
    uint32_t gnode_cap;
    uint32_t *g_head;
    uint32_t ghead_cap;
    uint32_t *layer_cnt;
    uint32_t *layer_cur;
    void *reord;
    size_t reord_cap;
} LabFsScratch;

typedef struct {
    float touch;
    float gap;
    int both_sides;
    uint32_t left;
} LabFsSurface;

// Copy raw indices of type 0 (u8), 1 (u16) or 2 (u32) into scratch storage.
// The minimum and maximum value include base_vertex. It returns 0 for an
// empty range, an unsupported type, allocation failure or a negative vertex.
int lab_fs_copy_indices(LabFsScratch *sc, const void *indices, int itype,
    uint32_t count, int32_t base, int64_t *out_min, int64_t *out_max);

// Group the triangles in sc->ix into pieces of connected triangles that share
// a vertex index, in draw order. It writes exclusive end triangle indices to
// run_end and component roots to run_comp. It returns the run count, or 0 for
// an empty or too large mesh or allocation failure.
uint32_t lab_fs_piece_runs(LabFsScratch *sc, uint32_t ntri);

// Reserve scratch storage for run and triangle data before a caller fills
// boxes or triangle corners. It returns 0 on allocation failure.
int lab_fs_reserve_runs(LabFsScratch *sc, uint32_t nruns);
int lab_fs_reserve_tris(LabFsScratch *sc, uint32_t ntri);

// Byte size of one 3-component position for a supported synthetic format.
uint32_t lab_fs_pos_bytes(uint32_t format);

// Whether a format holds real float distances rather than raw integers.
int lab_fs_pos_float(uint32_t format);

// Decode one 3-component position. It rejects an unknown format, a NaN, an
// infinity or a magnitude above 1e30.
int lab_fs_decode_pos3(const uint8_t *p, uint32_t format, float out[3]);

// Whether two axis-aligned boxes (min xyz, max xyz) may share a point. A flat
// axis (extent <= eps) may separate by eps; a thick axis needs overlap.
int lab_fs_boxes_meet(const float *a, const float *b, float eps);

// Whether two boxes come within pad of each other, including a shared face.
int lab_fs_boxes_near(const float *a, const float *b, float pad);

// Unit normal of (b - a) x (c - a), or 0 without an area.
int lab_fs_normal(const float tri[3][3], float n[3]);

// Whether a triangle's corners may reach a box within pad.
int lab_fs_tri_box_meets(const float tri[3][3], const float *box, float pad);

// Whether two triangles cover a common area of one surface. Their normals
// must be within 60 degrees. The shared area must be wider than touch or a
// quarter of the narrower triangle, whichever is smaller. The height
// difference in the common area must stay within gap.
int lab_fs_tris_overlap(const float a[3][3], const float b[3][3],
    const float *na, const float *nb, float touch, float gap, int both_sides);

// Compute the overlap DAG longest-path layer for each run in draw order. Every
// earlier intersecting run of a different component raises the layer. With
// sf, a triangle surface test refines box contact. A NULL sf uses boxes only.
// It returns 1 plus the maximum layer, or 0 for an invalid run count or
// allocation failure. out_monotonic is 1 when layers do not decrease.
uint32_t lab_fs_layer_runs(LabFsScratch *sc, uint32_t nruns,
    const float all[6], float eps, LabFsSurface *sf, int *out_monotonic);

// Build cumulative triangle end offsets per layer into out_ends. When
// monotonic is set, runs stay in draw order and *out_bytes is 0. Otherwise a
// stable counting sort writes reordered indices to sc->reord as uint16 for
// itype 0 or 1, or uint32 for itype 2. It returns 0 for an invalid layer count
// or allocation failure.
int lab_fs_build_layers(LabFsScratch *sc, uint32_t nruns, uint32_t nlayers,
    int monotonic, int itype, uint32_t *out_ends, size_t *out_bytes);

// Release all scratch storage and clear the structure.
void lab_fs_scratch_free(LabFsScratch *sc);

#endif
