#include "feedback_split.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "feedback split contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static void set_box(float b[6], float x0, float y0, float z0,
    float x1, float y1, float z1) {
    b[0] = x0; b[1] = y0; b[2] = z0;
    b[3] = x1; b[4] = y1; b[5] = z1;
}

static void add_quad(uint16_t *ix, uint32_t *t, uint16_t v0) {
    ix[(*t) * 3 + 0] = v0 + 0;
    ix[(*t) * 3 + 1] = v0 + 1;
    ix[(*t) * 3 + 2] = v0 + 2;
    ++*t;
    ix[(*t) * 3 + 0] = v0 + 0;
    ix[(*t) * 3 + 1] = v0 + 2;
    ix[(*t) * 3 + 2] = v0 + 3;
    ++*t;
}

static void brute_layers(const LabFsScratch *sc, uint32_t *out,
    uint32_t nruns, float eps) {
    for (uint32_t r = 0; r < nruns; ++r) {
        uint32_t lay = 0;
        for (uint32_t q = 0; q < r; ++q) {
            if (sc->run_comp[q] != sc->run_comp[r]
                && lab_fs_boxes_meet(sc->box[q], sc->box[r], eps)) {
                uint32_t cand = out[q] + 1;
                if (cand > lay) lay = cand;
            }
        }
        out[r] = lay;
    }
}

static uint32_t lcg(uint32_t *s) {
    *s = *s * 1664525u + 1013904223u;
    return *s;
}

static int set_tris(LabFsScratch *sc, const float (*tri)[3][3],
    uint32_t ntri, float all[6]) {
    if (!ntri || ntri > sc->run_cap || ntri > sc->tri_cap) return 0;
    for (unsigned c = 0; c < 3; ++c) {
        all[c] = 1.e30f;
        all[3 + c] = -1.e30f;
    }
    for (uint32_t t = 0; t < ntri; ++t) {
        memcpy(sc->tri_pos[t], tri[t], sizeof(tri[t]));
        lab_fs_normal(tri[t], sc->tri_nrm[t]);
        sc->run_comp[t] = t;
        sc->run_end[t] = t + 1;
        for (unsigned c = 0; c < 3; ++c) {
            float lo = fminf(tri[t][0][c], fminf(tri[t][1][c], tri[t][2][c]));
            float hi = fmaxf(tri[t][0][c], fmaxf(tri[t][1][c], tri[t][2][c]));
            sc->box[t][c] = lo;
            sc->box[t][3 + c] = hi;
            if (lo < all[c]) all[c] = lo;
            if (hi > all[3 + c]) all[3 + c] = hi;
        }
    }
    return 1;
}

static uint32_t tri_layers(LabFsScratch *sc, uint32_t ntri,
    const float all[6], int exact, int both_sides) {
    float ext = fmaxf(all[3] - all[0],
        fmaxf(all[4] - all[1], all[5] - all[2]));
    LabFsSurface sf = {
        ext / LAB_FS_EPS_DIV,
        ext / LAB_FS_NEAR_DIV,
        both_sides,
        LAB_FS_SURFACE_TESTS,
    };
    int mono = 0;
    return lab_fs_layer_runs(sc, ntri, all, ext / LAB_FS_EPS_DIV,
        exact ? &sf : NULL, &mono);
}

int main(void) {
    LabFsScratch sc;
    memset(&sc, 0, sizeof(sc));
    unsigned rejected = 0;
    unsigned decoded = 0;
    unsigned overlap_cases = 0;
    unsigned layer_checks = 0;

    // Position formats, byte sizes and rejection of non-finite inputs.
    float f3[3] = { 1.5f, -2.25f, 3.0f }, out[3];
    CHECK(lab_fs_pos_bytes(LAB_FS_POS_F32) == 12);
    CHECK(lab_fs_pos_bytes(LAB_FS_POS_F16) == 6);
    CHECK(lab_fs_pos_bytes(LAB_FS_POS_U16) == 6);
    CHECK(lab_fs_pos_bytes(LAB_FS_POS_I16) == 6);
    CHECK(lab_fs_pos_bytes(0) == 0);
    rejected++;
    CHECK(lab_fs_pos_float(LAB_FS_POS_F32) && lab_fs_pos_float(LAB_FS_POS_F16));
    CHECK(!lab_fs_pos_float(LAB_FS_POS_U16) && !lab_fs_pos_float(LAB_FS_POS_I16));
    CHECK(lab_fs_decode_pos3((const uint8_t *)f3, LAB_FS_POS_F32, out));
    CHECK(out[0] == 1.5f && out[1] == -2.25f && out[2] == 3.0f);
    decoded++;
    uint16_t h3[3] = { 0x3c00, 0xc000, 0x0000 };
    CHECK(lab_fs_decode_pos3((const uint8_t *)h3, LAB_FS_POS_F16, out));
    CHECK(out[0] == 1.0f && out[1] == -2.0f && out[2] == 0.0f);
    decoded++;
    uint16_t u3[3] = { 10, 20, 65000 };
    CHECK(lab_fs_decode_pos3((const uint8_t *)u3, LAB_FS_POS_U16, out));
    CHECK(out[0] == 10.0f && out[1] == 20.0f && out[2] == 65000.0f);
    decoded++;
    int16_t s3[3] = { -100, 0, 1234 };
    CHECK(lab_fs_decode_pos3((const uint8_t *)s3, LAB_FS_POS_I16, out));
    CHECK(out[0] == -100.0f && out[1] == 0.0f && out[2] == 1234.0f);
    decoded++;
    uint16_t nan_h[3] = { 0x7e00, 0, 0 };
    CHECK(!lab_fs_decode_pos3((const uint8_t *)nan_h, LAB_FS_POS_F16, out));
    rejected++;
    float big_f[3] = { 1.e35f, 0, 0 };
    CHECK(!lab_fs_decode_pos3((const uint8_t *)big_f, LAB_FS_POS_F32, out));
    rejected++;
    CHECK(!lab_fs_decode_pos3((const uint8_t *)f3, 0, out));
    rejected++;

    // Index copy for all types, with base vertex and negative rejection.
    uint8_t ix8[3] = { 1, 2, 3 };
    uint16_t ix16[12];
    uint32_t ix32[3] = { 7, 8, 9 };
    int64_t mn = 0, mx = 0;
    CHECK(lab_fs_copy_indices(&sc, ix8, 0, 3, 2, &mn, &mx));
    CHECK(mn == 3 && mx == 5);
    CHECK(lab_fs_copy_indices(&sc, ix32, 2, 3, 0, &mn, &mx));
    CHECK(mn == 7 && mx == 9);
    CHECK(!lab_fs_copy_indices(&sc, ix8, 0, 3, -2, &mn, &mx));
    rejected++;
    CHECK(!lab_fs_copy_indices(&sc, ix8, 3, 3, 0, &mn, &mx));
    rejected++;
    CHECK(!lab_fs_copy_indices(&sc, ix8, 0, 0, 0, &mn, &mx));
    rejected++;

    // Connected pieces from shared vertex indices, in draw order.
    uint32_t t = 0;
    uint32_t nruns = 0;
    add_quad(ix16, &t, 0);
    CHECK(lab_fs_copy_indices(&sc, ix16, 1, t * 3, 0, &mn, &mx));
    CHECK(mn == 0 && mx == 3);
    nruns = lab_fs_piece_runs(&sc, t);
    CHECK(nruns == 1 && sc.run_end[0] == 2);
    CHECK(lab_fs_piece_runs(&sc, 0) == 0);
    rejected++;

    t = 0;
    add_quad(ix16, &t, 0);
    add_quad(ix16, &t, 4);
    CHECK(lab_fs_copy_indices(&sc, ix16, 1, t * 3, 0, &mn, &mx));
    nruns = lab_fs_piece_runs(&sc, t);
    CHECK(nruns == 2 && sc.run_end[0] == 2 && sc.run_end[1] == 4);
    CHECK(sc.run_comp[0] != sc.run_comp[1]);

    // A piece split around another piece stays one component root.
    uint16_t split[18] = { 0, 1, 2, 0, 2, 3, 10, 11, 12, 10, 12, 13,
        4, 1, 2, 4, 2, 3 };
    CHECK(lab_fs_copy_indices(&sc, split, 1, 18, 0, &mn, &mx));
    nruns = lab_fs_piece_runs(&sc, 6);
    CHECK(nruns == 3);
    CHECK(sc.run_comp[0] == sc.run_comp[2]);
    CHECK(sc.run_comp[0] != sc.run_comp[1]);

    // One thousand paired pieces force the spatial grid path.
    enum { PAIRS = 500, GRID_RUNS = 1000 };
    uint16_t *pair_ix = (uint16_t *)malloc(sizeof(*pair_ix) * PAIRS * 12);
    CHECK(pair_ix);
    t = 0;
    for (uint32_t p = 0; p < PAIRS; ++p) {
        add_quad(pair_ix, &t, (uint16_t)(p * 8));
        add_quad(pair_ix, &t, (uint16_t)(p * 8 + 4));
    }
    CHECK(lab_fs_copy_indices(&sc, pair_ix, 1, t * 3, 0, &mn, &mx));
    nruns = lab_fs_piece_runs(&sc, t);
    CHECK(nruns == PAIRS * 2);
    free(pair_ix);
    for (uint32_t p = 0; p < PAIRS; ++p) {
        float x = (float)(p % 25) * 4.0f;
        float z = (float)(p / 25) *4.0f;
        set_box(sc.box[2 * p], x, 0.0f, z, x + 2.0f, 0.0f, z + 2.0f);
        set_box(sc.box[2 * p + 1], x + 0.5f, 0.0f, z + 0.5f,
            x + 2.5f, 0.0f, z + 2.5f);
    }
    float all[6] = { 0, 0, 0, 100.0f, 0, 80.0f };
    int mono = 0;
    uint32_t nlayers = lab_fs_layer_runs(&sc, nruns, all, 0.05f, NULL, &mono);
    CHECK(nlayers == 2 && mono == 0);
    uint32_t ends[2] = { 0, 0 };
    size_t bytes = 0;
    CHECK(lab_fs_build_layers(&sc, nruns, nlayers, mono, 1, ends, &bytes));
    CHECK(ends[0] == PAIRS * 2 && ends[1] == PAIRS * 4);
    CHECK(bytes == (size_t)PAIRS * 12 * sizeof(uint16_t));
    const uint16_t *reord = (const uint16_t *)sc.reord;
    for (uint32_t p = 0; p < PAIRS; ++p) {
        CHECK(reord[p * 6] == (uint16_t)(p * 8));
        CHECK(reord[(PAIRS + p) * 6] == (uint16_t)(p * 8 + 4));
    }
    layer_checks++;

    // Direct path: disjoint pieces share a layer; a stack of three orders.
    float box_tmp[6];
    set_box(box_tmp, 0, 0, 0, 1, 0, 1);
    float other[6];
    set_box(other, 5, 0, 5, 6, 0, 6);
    CHECK(!lab_fs_boxes_meet(box_tmp, other, 0.001f));
    set_box(other, 0.9995f, 0, 0, 2, 0, 1);
    CHECK(lab_fs_boxes_meet(box_tmp, other, 0.001f));
    CHECK(lab_fs_boxes_meet(box_tmp, other, 0.0f));
    set_box(other, 1.0005f, 0, 0, 2, 0, 1);
    CHECK(!lab_fs_boxes_meet(box_tmp, other, 0.001f));
    CHECK(lab_fs_boxes_near(box_tmp, other, 0.001f));
    overlap_cases += 6;

    CHECK(lab_fs_reserve_runs(&sc, 6));
    sc.run_comp[0] = 0; sc.run_end[0] = 1;
    sc.run_comp[1] = 1; sc.run_end[1] = 2;
    sc.run_comp[2] = 0; sc.run_end[2] = 3;
    set_box(sc.box[0], 0, 0, 0, 2, 0, 2);
    set_box(sc.box[1], 0, 0, 0, 2, 0, 2);
    set_box(sc.box[2], 0, 0, 0, 2, 0, 2);
    float all2[6] = { 0, 0, 0, 2, 0, 2 };
    nlayers = lab_fs_layer_runs(&sc, 3, all2, 0.001f, NULL, &mono);
    CHECK(nlayers == 3 && mono == 1);
    CHECK(sc.run_layer[0] == 0 && sc.run_layer[1] == 1
        && sc.run_layer[2] == 2);
    uint32_t ends3[3] = { 0, 0, 0 };
    CHECK(lab_fs_build_layers(&sc, 3, nlayers, mono, 1, ends3, &bytes));
    CHECK(bytes == 0 && ends3[0] == 1 && ends3[1] == 2 && ends3[2] == 3);
    layer_checks++;

    // Grid path must match the brute-force layers, including overflow boxes.
    const uint32_t grid_runs = GRID_RUNS;
    CHECK(lab_fs_reserve_runs(&sc, grid_runs));
    uint32_t rng = 0x12345678u;
    float grid_all[6] = { 1.e30f, 1.e30f, 1.e30f, -1.e30f, -1.e30f, -1.e30f };
    for (uint32_t r = 0; r < grid_runs; ++r) {
        sc.run_comp[r] = r;
        sc.run_end[r] = r + 1;
        if (r == 10 || r == 400) {
            set_box(sc.box[r], 0, 0, 0, 50, 0, 50);
        } else {
            float x = (float)(lcg(&rng) % 5000) * 0.01f;
            float z = (float)(lcg(&rng) % 5000) * 0.01f;
            float w = 0.5f + (float)(lcg(&rng) % 400) * 0.01f;
            float h = 0.5f + (float)(lcg(&rng) % 400) * 0.01f;
            float y = (r & 7) == 0 ? 0.0005f : 0.0f;
            set_box(sc.box[r], x, y, z, x + w, y, z + h);
        }
        for (unsigned c = 0; c < 3; ++c) {
            if (sc.box[r][c] < grid_all[c]) grid_all[c] = sc.box[r][c];
            if (sc.box[r][3 + c] > grid_all[3 + c])
                grid_all[3 + c] = sc.box[r][3 + c];
        }
    }
    uint32_t *ref = (uint32_t *)malloc(sizeof(*ref) * grid_runs);
    CHECK(ref);
    float eps = 0.025f;
    brute_layers(&sc, ref, grid_runs, eps);
    nlayers = lab_fs_layer_runs(&sc, grid_runs, grid_all, eps, NULL, &mono);
    CHECK(nlayers >= 3);
    for (uint32_t r = 0; r < grid_runs; ++r) CHECK(sc.run_layer[r] == ref[r]);
    brute_layers(&sc, ref, grid_runs, 0.0f);
    nlayers = lab_fs_layer_runs(&sc, grid_runs, grid_all, 0.0f, NULL, &mono);
    CHECK(nlayers >= 1);
    for (uint32_t r = 0; r < grid_runs; ++r) CHECK(sc.run_layer[r] == ref[r]);
    free(ref);
    layer_checks += 2;

    // Zero-extent and tiny-extent meshes still layer through the grid.
    enum { DEGENERATE = LAB_FS_GRID_THRESHOLD + 64 };
    static float tris[2 * DEGENERATE][3][3];
    CHECK(lab_fs_reserve_runs(&sc, DEGENERATE));
    CHECK(lab_fs_reserve_tris(&sc, DEGENERATE));
    for (uint32_t i = 0; i < DEGENERATE; ++i)
        for (int v = 0; v < 3; ++v) {
            tris[i][v][0] = 1.0f;
            tris[i][v][1] = 2.0f;
            tris[i][v][2] = 3.0f;
        }
    float all3[6];
    CHECK(set_tris(&sc, tris, DEGENERATE, all3));
    CHECK(tri_layers(&sc, DEGENERATE, all3, 0, 0) >= 1);
    CHECK(tri_layers(&sc, DEGENERATE, all3, 1, 0) >= 1);
    for (uint32_t i = 0; i < DEGENERATE; ++i) {
        float d = (float)(i % 4) * 2.5e-10f;
        tris[i][0][0] = 1.0f + d;
        tris[i][0][1] = 2.0f;
        tris[i][0][2] = 3.0f;
        tris[i][1][0] = 1.0f + d + 1.e-10f;
        tris[i][1][1] = 2.0f;
        tris[i][1][2] = 3.0f;
        tris[i][2][0] = 1.0f + d;
        tris[i][2][1] = 2.0f;
        tris[i][2][2] = 3.0f + 1.e-10f;
    }
    CHECK(set_tris(&sc, tris, DEGENERATE, all3));
    CHECK(tri_layers(&sc, DEGENERATE, all3, 0, 0) >= 1);
    CHECK(tri_layers(&sc, DEGENERATE, all3, 1, 0) >= 1);
    layer_checks += 2;

    // Surface matching: a dome of separate patches and a second copy above.
    enum { DOME_N = 12, DOME_TRIS = 2 * DOME_N * DOME_N };
    static float dome[2 * DOME_TRIS][3][3];
    t = 0;
    for (int copy = 0; copy < 2; ++copy)
        for (int z = 0; z < DOME_N; ++z)
            for (int x = 0; x < DOME_N; ++x) {
                float q[4][3];
                for (int k = 0; k < 4; ++k) {
                    float px = (float)(x + (k & 1)) - DOME_N / 2.0f;
                    float pz = (float)(z + (k >> 1)) - DOME_N / 2.0f;
                    q[k][0] = 0.8f * px - 0.6f * pz;
                    q[k][2] = 0.6f * px + 0.8f * pz;
                    q[k][1] = 6.0f - 0.08f * (px * px + pz * pz)
                        + 0.02f * (float)copy;
                }
                memcpy(dome[t][0], q[0], 12);
                memcpy(dome[t][1], q[2], 12);
                memcpy(dome[t++][2], q[1], 12);
                memcpy(dome[t][0], q[1], 12);
                memcpy(dome[t][1], q[2], 12);
                memcpy(dome[t++][2], q[3], 12);
            }
    float dome_all[6];
    CHECK(lab_fs_reserve_runs(&sc, 2 * DOME_TRIS));
    CHECK(lab_fs_reserve_tris(&sc, 2 * DOME_TRIS));
    CHECK(set_tris(&sc, dome, DOME_TRIS, dome_all));
    CHECK(tri_layers(&sc, DOME_TRIS, dome_all, 0, 0) > 8);
    CHECK(tri_layers(&sc, DOME_TRIS, dome_all, 1, 0) == 1);
    CHECK(set_tris(&sc, dome, 2 * DOME_TRIS, dome_all));
    CHECK(tri_layers(&sc, 2 * DOME_TRIS, dome_all, 1, 0) == 2);
    for (uint32_t i = 0; i < DOME_TRIS; ++i)
        CHECK(sc.run_layer[DOME_TRIS + i] == 1);
    LabFsSurface none = {
        12.0f / LAB_FS_EPS_DIV, 12.0f / LAB_FS_NEAR_DIV, 0, 0,
    };
    CHECK(lab_fs_layer_runs(&sc, 2 * DOME_TRIS, dome_all,
        12.0f / LAB_FS_EPS_DIV, &none, &mono)
        >= tri_layers(&sc, 2 * DOME_TRIS, dome_all, 0, 0));
    none.left = 5000;
    CHECK(lab_fs_layer_runs(&sc, 2 * DOME_TRIS, dome_all,
        12.0f / LAB_FS_EPS_DIV, &none, &mono) >= 2 && !none.left);
    for (uint32_t i = 0; i < DOME_TRIS; ++i)
        CHECK(sc.run_layer[DOME_TRIS + i] > sc.run_layer[i]);
    layer_checks += 4;

    // Facing, distance, shared face, thin slivers and no-area triangles.
    float facing[3][3][3] = {
        { { 0, 0, 0 }, { 0, 0, 4 }, { 4, 0.1f, 0 } },
        { { 0, 0, 0 }, { 4, 0.1f, 0 }, { 0, 0, 4 } },
        { { 0, 0.5f, 0 }, { 0, 0.5f, 4 }, { 4, 0.6f, 0 } },
    };
    float f_all[6];
    CHECK(set_tris(&sc, facing, 2, f_all));
    CHECK(tri_layers(&sc, 2, f_all, 0, 0) == 2);
    CHECK(tri_layers(&sc, 2, f_all, 1, 0) == 1);
    CHECK(tri_layers(&sc, 2, f_all, 1, 1) == 2);
    CHECK(set_tris(&sc, facing, 3, f_all));
    CHECK(tri_layers(&sc, 3, f_all, 1, 1) == 2);
    float flat[2][3][3] = {
        { { 0, 0, 0 }, { 0, 0, 4 }, { 4, 0.1f, 0 } },
        { { 0, 0, 0 }, { 1, 0, 1 }, { 2, 0, 2 } },
    };
    CHECK(set_tris(&sc, flat, 2, f_all));
    CHECK(tri_layers(&sc, 2, f_all, 1, 1) == 1);
    float shared[4][3][3] = {
        { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
        { { 1, 0, 0 }, { 1, 1, 0 }, { 1, 0, 1 } },
        { { 1, 0, 0 }, { 2, 0, 0 }, { 1, 0, 1 } },
        { { 1, 0, 0 }, { 1, 1, 0 }, { 1, 0, 1 } },
    };
    CHECK(set_tris(&sc, shared, 4, f_all));
    for (int k = 0; k < 2; ++k) {
        sc.run_end[k] = (uint32_t)(2 * k + 2);
        for (unsigned c = 0; c < 3; ++c) {
            sc.box[k][c] = c == 0 ? (float)k : 0.0f;
            sc.box[k][3 + c] = c == 0 ? (float)k + 1.0f : 1.0f;
        }
    }
    CHECK(tri_layers(&sc, 2, f_all, 1, 0) == 2);
    float thin[2][3][3] = {
        { { 0, 0, 0 }, { 100, 0, 0 }, { 0, 0, 0.04f } },
        { { 0, 0, 0 }, { 100, 0, 0 }, { 0, 0, 0.04f } },
    };
    CHECK(set_tris(&sc, thin, 2, f_all));
    CHECK(tri_layers(&sc, 2, f_all, 1, 0) == 2);
    float edge[2][3][3] = {
        { { 0, 0, 0 }, { 100, 0, 0 }, { 0, 0, 0.04f } },
        { { 0, 0, 0 }, { 0, 0, -0.04f }, { 100, 0, 0 } },
    };
    CHECK(set_tris(&sc, edge, 2, f_all));
    CHECK(tri_layers(&sc, 2, f_all, 1, 1) == 1);
    layer_checks += 7;

    // Tilt and gap between two triangles.
    float a[3][3] = { { 0, 0, 0 }, { 4, 0, 0 }, { 0, 0, 4 } }, na[3], nb[3];
    CHECK(lab_fs_normal(a, na));
    for (int steep = 0; steep < 2; ++steep) {
        float k = steep ? 2.0f : 1.0f;
        float b[3][3] = { { 0, -k, 0 }, { 4, 3 * k, 0 }, { 0, -k, 4 } };
        CHECK(lab_fs_normal(b, nb));
        CHECK(lab_fs_tris_overlap(a, b, na, nb, 0.002f, 0.05f, 0)
            == !steep);
        overlap_cases++;
    }
    for (int k = 0; k < 4; ++k) {
        float y = (k & 1) ? 0.06f : 0.04f;
        if (k & 2) y = -y;
        float b[3][3] = { { 0, y, 0 }, { 4, y, 0 }, { 0, y, 4 } };
        CHECK(lab_fs_tris_overlap(a, b, na, na, 0.002f, 0.05f, 0)
            == !(k & 1));
        overlap_cases++;
    }

    // Random close pairs against dense sampling: any common sample is an
    // overlap, and a wide pair with real height must also report overlap.
    uint32_t sample_rng = 0x2468ace1u, found = 0, wide = 0;
    for (int n = 0; n < 300; ++n) {
        float pair[2][3][3], nr[2][3];
        for (int i = 0; i < 6; ++i) {
            float x = (float)(lcg(&sample_rng) >> 8 & 0xffff) / 65536.0f
                * 4.0f;
            float z = (float)(lcg(&sample_rng) >> 8 & 0xffff) / 65536.0f
                * 4.0f;
            pair[i / 3][i % 3][0] = x + (i >= 3 ? 1.5f : 0.0f);
            pair[i / 3][i % 3][1] = 0.0f;
            pair[i / 3][i % 3][2] = z;
        }
        if (!lab_fs_normal(pair[0], nr[0])
            || !lab_fs_normal(pair[1], nr[1]))
            continue;
        int in_both = 0;
        for (int i = 0; i < 1600; ++i) {
            float x = (float)(i % 40) * 0.14f + 0.07f;
            float z = (float)(i / 40) * 0.10f + 0.05f;
            int in[2];
            for (int k = 0; k < 2; ++k) {
                int pos = 0, neg = 0;
                for (int e = 0; e < 3; ++e) {
                    const float *p = pair[k][e];
                    const float *q = pair[k][(e + 1) % 3];
                    float s = (q[0] - p[0]) * (z - p[2])
                        - (q[2] - p[2]) * (x - p[0]);
                    pos += s > 0.02f;
                    neg += s < -0.02f;
                }
                in[k] = pos == 3 || neg == 3;
            }
            in_both += in[0] && in[1];
        }
        int got = lab_fs_tris_overlap(pair[0], pair[1], nr[0], nr[1],
            0.002f, 0.05f, 1);
        int is_wide = lab_fs_tris_overlap(pair[0], pair[1], nr[0], nr[1],
            0.5f, 0.05f, 1);
        if (in_both) CHECK(got);
        float height = 1.e30f;
        for (int k = 0; k < 2; ++k) {
            float area = 0, edge_len = 0;
            for (int e = 0; e < 3; ++e) {
                const float *p = pair[k][e];
                const float *q = pair[k][(e + 1) % 3];
                area += p[0] * q[2] - p[2] * q[0];
                edge_len = fmaxf(edge_len,
                    hypotf(q[0] - p[0], q[2] - p[2]));
            }
            height = fminf(height, fabsf(area) / edge_len);
        }
        if (is_wide && height > 1.0f) {
            CHECK(in_both);
            ++wide;
        }
        found += (uint32_t)got;
        overlap_cases++;
    }
    CHECK(found > 20 && found < 295 && wide > 5);

    // Reorder with a tiny run set, then invalid layer and reorder inputs.
    sc.run_end[0] = 1;
    sc.run_end[1] = 2;
    sc.run_end[2] = 3;
    sc.run_layer[0] = 0;
    sc.run_layer[1] = 1;
    sc.run_layer[2] = 0;
    CHECK(lab_fs_build_layers(&sc, 3, 2, 0, 1, ends3, &bytes));
    CHECK(ends3[0] == 2 && ends3[1] == 3 && bytes == 18);
    CHECK(lab_fs_layer_runs(&sc, 0, f_all, 0.001f, NULL, &mono) == 0);
    rejected++;
    CHECK(lab_fs_build_layers(&sc, 3, 0, 0, 1, ends3, &bytes) == 0);
    rejected++;
    CHECK(lab_fs_build_layers(&sc, 3, LAB_FS_MAX_LAYERS + 1u, 0, 1,
        ends3, &bytes) == 0);
    rejected++;
    CHECK(lab_fs_build_layers(&sc, 0, 2, 0, 1, ends3, &bytes) == 0);
    rejected++;
    CHECK(lab_fs_build_layers(&sc, 3, 2, 0, 7, ends3, &bytes) == 0);
    rejected++;
    CHECK(lab_fs_reserve_runs(&sc, 0) == 0);
    rejected++;
    CHECK(lab_fs_reserve_tris(&sc, LAB_FS_MAX_TRIS + 1u) == 0);
    rejected++;

    lab_fs_scratch_free(&sc);
    CHECK(sc.ix == NULL && sc.reord == NULL && sc.run_cap == 0);

    printf("PASS feedback split contract: decoded=%u overlap_cases=%u "
        "layers=%u grid_runs=%u runs=%u rejected=%u\n",
        decoded, overlap_cases, layer_checks, grid_runs, nruns, rejected);
    return 0;
}
