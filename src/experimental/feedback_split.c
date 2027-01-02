#include "feedback_split.h"
#include "feedback_bounds.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int grow_u32(uint32_t **p, uint32_t *cap, uint32_t need) {
    if (need <= *cap) return 1;
    uint32_t nc = *cap ? *cap : 256;
    while (nc < need) nc = nc < (1u << 30) ? nc * 2 : need;
    uint32_t *np = (uint32_t *)realloc(*p, sizeof(*np) * nc);
    if (!np) return 0;
    *p = np;
    *cap = nc;
    return 1;
}

static int ensure_runs(LabFsScratch *sc, uint32_t ntri) {
    if (ntri <= sc->run_cap) return 1;
    uint32_t nc = sc->run_cap ? sc->run_cap : 256;
    while (nc < ntri) nc = nc < (1u << 30) ? nc * 2 : ntri;
    uint32_t *re = (uint32_t *)realloc(sc->run_end, sizeof(*re) * nc);
    if (re) sc->run_end = re;
    uint32_t *rc = (uint32_t *)realloc(sc->run_comp, sizeof(*rc) * nc);
    if (rc) sc->run_comp = rc;
    uint32_t *rl = (uint32_t *)realloc(sc->run_layer, sizeof(*rl) * nc);
    if (rl) sc->run_layer = rl;
    uint32_t *rs = (uint32_t *)realloc(sc->run_stamp, sizeof(*rs) * nc);
    if (rs) sc->run_stamp = rs;
    float (*bx)[6] = (float (*)[6])realloc(sc->box, sizeof(*bx) * nc);
    if (bx) sc->box = bx;
    if (!re || !rc || !rl || !rs || !bx) return 0;
    sc->run_cap = nc;
    return 1;
}

static int ensure_tris(LabFsScratch *sc, uint32_t ntri) {
    if (ntri <= sc->tri_cap) return 1;
    uint32_t nc = sc->tri_cap ? sc->tri_cap : 256;
    while (nc < ntri) nc = nc < (1u << 30) ? nc * 2 : ntri;
    void *p = realloc(sc->tri_pos, sizeof(*sc->tri_pos) * nc);
    if (p) sc->tri_pos = p;
    void *n = realloc(sc->tri_nrm, sizeof(*sc->tri_nrm) * nc);
    if (n) sc->tri_nrm = n;
    if (!p || !n) return 0;
    sc->tri_cap = nc;
    return 1;
}

static int ensure_reord(LabFsScratch *sc, size_t bytes) {
    if (bytes <= sc->reord_cap) return 1;
    size_t nc = sc->reord_cap ? sc->reord_cap : 4096;
    while (nc < bytes) nc *= 2;
    void *np = realloc(sc->reord, nc);
    if (!np) return 0;
    sc->reord = np;
    sc->reord_cap = nc;
    return 1;
}

static int ensure_gnode(LabFsScratch *sc, uint32_t need) {
    if (need <= sc->gnode_cap) return 1;
    uint32_t nc = sc->gnode_cap ? sc->gnode_cap : 4096;
    while (nc < need) nc = nc < (1u << 30) ? nc * 2 : need;
    uint32_t *gr = (uint32_t *)realloc(sc->g_run, sizeof(*gr) * nc);
    if (gr) sc->g_run = gr;
    uint32_t *gn = (uint32_t *)realloc(sc->g_next, sizeof(*gn) * nc);
    if (gn) sc->g_next = gn;
    if (!gr || !gn) return 0;
    sc->gnode_cap = nc;
    return 1;
}

static int ensure_uf(LabFsScratch *sc, uint32_t need) {
    if (need <= sc->uf_cap) return 1;
    uint32_t nc = sc->uf_cap ? sc->uf_cap : 256;
    while (nc < need) nc = nc < (1u << 30) ? nc * 2 : need;
    uint32_t *p = (uint32_t *)realloc(sc->par, sizeof(*p) * nc);
    if (p) sc->par = p;
    uint32_t *t = (uint32_t *)realloc(sc->tri, sizeof(*t) * nc);
    if (t) sc->tri = t;
    if (!p || !t) return 0;
    sc->uf_cap = nc;
    return 1;
}

static int ensure_hash(LabFsScratch *sc, uint32_t need) {
    if (need <= sc->hash_cap) return 1;
    uint32_t nc = sc->hash_cap ? sc->hash_cap : 512;
    while (nc < need) nc = nc < (1u << 30) ? nc * 2 : need;
    uint32_t *k = (uint32_t *)realloc(sc->key, sizeof(*k) * nc);
    if (k) sc->key = k;
    uint32_t *nd = (uint32_t *)realloc(sc->node, sizeof(*nd) * nc);
    if (nd) sc->node = nd;
    if (!k || !nd) return 0;
    sc->hash_cap = nc;
    return 1;
}

void lab_fs_scratch_free(LabFsScratch *sc) {
    if (!sc) return;
    free(sc->ix);
    free(sc->par);
    free(sc->tri);
    free(sc->key);
    free(sc->node);
    free(sc->run_end);
    free(sc->run_comp);
    free(sc->run_layer);
    free(sc->run_stamp);
    free(sc->box);
    free(sc->tri_pos);
    free(sc->tri_nrm);
    free(sc->g_run);
    free(sc->g_next);
    free(sc->g_head);
    free(sc->layer_cnt);
    free(sc->layer_cur);
    free(sc->reord);
    memset(sc, 0, sizeof(*sc));
}

int lab_fs_copy_indices(LabFsScratch *sc, const void *indices, int itype,
    uint32_t count, int32_t base, int64_t *out_min, int64_t *out_max) {
    if (!sc || !indices || !count || !out_min || !out_max) return 0;
    if (itype < 0 || itype > 2) return 0;
    if (!grow_u32(&sc->ix, &sc->ix_cap, count)) return 0;
    int64_t min_v = INT64_MAX, max_v = INT64_MIN;
    uint32_t *dst = sc->ix;
    if (itype == 0) {
        const uint8_t *p = (const uint8_t *)indices;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t v = p[i];
            dst[i] = v;
            int64_t vi = (int64_t)v + base;
            if (vi < min_v) min_v = vi;
            if (vi > max_v) max_v = vi;
        }
    } else if (itype == 1) {
        const uint16_t *p = (const uint16_t *)indices;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t v = p[i];
            dst[i] = v;
            int64_t vi = (int64_t)v + base;
            if (vi < min_v) min_v = vi;
            if (vi > max_v) max_v = vi;
        }
    } else {
        const uint32_t *p = (const uint32_t *)indices;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t v = p[i];
            dst[i] = v;
            int64_t vi = (int64_t)v + base;
            if (vi < min_v) min_v = vi;
            if (vi > max_v) max_v = vi;
        }
    }
    if (min_v < 0) return 0;
    *out_min = min_v;
    *out_max = max_v;
    return 1;
}

static uint32_t find_root(uint32_t *par, uint32_t a) {
    while (par[a] != a) {
        par[a] = par[par[a]];
        a = par[a];
    }
    return a;
}

uint32_t lab_fs_piece_runs(LabFsScratch *sc, uint32_t ntri) {
    if (!sc || !ntri || ntri > LAB_FS_MAX_TRIS) return 0;
    uint32_t n = 3 * ntri;
    uint32_t hn = 1;
    while (hn < 2 * n) hn <<= 1;
    if (!ensure_uf(sc, n) || !ensure_hash(sc, hn) || !ensure_runs(sc, ntri))
        return 0;
    int shift = 64 - __builtin_ctz(hn);
    uint32_t *key = sc->key, *node = sc->node;
    uint32_t *par = sc->par, *tri = sc->tri;
    const uint32_t *ix = sc->ix;
    memset(node, 0xff, sizeof(*node) * hn);
    uint32_t nodes = 0;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t v = ix[i];
        uint32_t h = (uint32_t)((uint64_t)v * 0x9E3779B97F4A7C15ull >> shift);
        while (node[h] != UINT32_MAX && key[h] != v) h = (h + 1) & (hn - 1);
        if (node[h] == UINT32_MAX) {
            key[h] = v;
            node[h] = nodes;
            par[nodes] = nodes;
            ++nodes;
        }
        tri[i] = node[h];
    }
    for (uint32_t t = 0; t < ntri; ++t) {
        uint32_t a = find_root(par, tri[3 * t]);
        for (unsigned k = 1; k < 3; ++k) {
            uint32_t b = find_root(par, tri[3 * t + k]);
            if (a != b) par[b] = a;
        }
    }
    uint32_t runs = 0;
    for (uint32_t t = 1; t <= ntri; ++t) {
        uint32_t c = find_root(par, tri[3 * t - 3]);
        if (t < ntri && find_root(par, tri[3 * t]) == c) continue;
        sc->run_comp[runs] = c;
        sc->run_end[runs] = t;
        ++runs;
    }
    return runs;
}

int lab_fs_reserve_runs(LabFsScratch *sc, uint32_t nruns) {
    if (!sc || !nruns || nruns > LAB_FS_MAX_TRIS) return 0;
    return ensure_runs(sc, nruns);
}

int lab_fs_reserve_tris(LabFsScratch *sc, uint32_t ntri) {
    if (!sc || !ntri || ntri > LAB_FS_MAX_TRIS) return 0;
    return ensure_tris(sc, ntri);
}

uint32_t lab_fs_pos_bytes(uint32_t format) {
    switch (format) {
    case LAB_FS_POS_F32: return 12;
    case LAB_FS_POS_F16:
    case LAB_FS_POS_U16:
    case LAB_FS_POS_I16: return 6;
    default: return 0;
    }
}

int lab_fs_pos_float(uint32_t format) {
    return format == LAB_FS_POS_F32 || format == LAB_FS_POS_F16;
}

int lab_fs_decode_pos3(const uint8_t *p, uint32_t format, float out[3]) {
    if (!p || !out) return 0;
    switch (format) {
    case LAB_FS_POS_F32:
        memcpy(out, p, 12);
        break;
    case LAB_FS_POS_F16: {
        uint16_t h[3];
        memcpy(h, p, 6);
        out[0] = lab_fb_half_to_float(h[0]);
        out[1] = lab_fb_half_to_float(h[1]);
        out[2] = lab_fb_half_to_float(h[2]);
        break;
    }
    case LAB_FS_POS_U16: {
        uint16_t u[3];
        memcpy(u, p, 6);
        out[0] = (float)u[0];
        out[1] = (float)u[1];
        out[2] = (float)u[2];
        break;
    }
    case LAB_FS_POS_I16: {
        int16_t s[3];
        memcpy(s, p, 6);
        out[0] = (float)s[0];
        out[1] = (float)s[1];
        out[2] = (float)s[2];
        break;
    }
    default:
        return 0;
    }
    for (unsigned c = 0; c < 3; ++c)
        if (!(out[c] == out[c]) || out[c] > 1.e30f || out[c] < -1.e30f)
            return 0;
    return 1;
}

int lab_fs_boxes_meet(const float *a, const float *b, float eps) {
    for (unsigned c = 0; c < 3; ++c) {
        if (a[3 + c] - a[c] <= eps || b[3 + c] - b[c] <= eps) {
            if (a[c] > b[3 + c] + eps || b[c] > a[3 + c] + eps) return 0;
        } else if (a[c] >= b[3 + c] || b[c] >= a[3 + c]) {
            return 0;
        }
    }
    return 1;
}

int lab_fs_boxes_near(const float *a, const float *b, float pad) {
    for (unsigned c = 0; c < 3; ++c)
        if (a[c] > b[3 + c] + pad || b[c] > a[3 + c] + pad) return 0;
    return 1;
}

static float dot3(const float *a, const float *b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

int lab_fs_normal(const float tri[3][3], float n[3]) {
    if (!tri || !n) return 0;
    float u[3], v[3];
    for (unsigned c = 0; c < 3; ++c) {
        u[c] = tri[1][c] - tri[0][c];
        v[c] = tri[2][c] - tri[0][c];
    }
    n[0] = u[1] * v[2] - u[2] * v[1];
    n[1] = u[2] * v[0] - u[0] * v[2];
    n[2] = u[0] * v[1] - u[1] * v[0];
    float l = sqrtf(dot3(n, n));
    if (!(l > 0.0f) || !(l < 1.e30f)) {
        n[0] = n[1] = n[2] = 0.0f;
        return 0;
    }
    for (unsigned c = 0; c < 3; ++c) n[c] /= l;
    return 1;
}

int lab_fs_tri_box_meets(const float tri[3][3], const float *box, float pad) {
    for (unsigned c = 0; c < 3; ++c) {
        if (tri[0][c] > box[3 + c] + pad && tri[1][c] > box[3 + c] + pad
            && tri[2][c] > box[3 + c] + pad)
            return 0;
        if (tri[0][c] < box[c] - pad && tri[1][c] < box[c] - pad
            && tri[2][c] < box[c] - pad)
            return 0;
    }
    return 1;
}

static float plane_height(const float tri[3][3], float x, float y) {
    float ax = tri[1][0] - tri[0][0], ay = tri[1][1] - tri[0][1];
    float bx = tri[2][0] - tri[0][0], by = tri[2][1] - tri[0][1];
    float d = ax * by - ay * bx;
    float px = x - tri[0][0], py = y - tri[0][1];
    return tri[0][2]
        + ((px * by - py * bx) * (tri[1][2] - tri[0][2])
            + (ax * py - ay * px) * (tri[2][2] - tri[0][2])) / d;
}

int lab_fs_tris_overlap(const float a[3][3], const float b[3][3],
    const float *na, const float *nb, float touch, float gap, int both_sides) {
    if (!a || !b || !na || !nb) return 0;
    float facing = dot3(na, nb), s = 1.0f;
    if (both_sides && facing < 0.0f) {
        facing = -facing;
        s = -1.0f;
    }
    if (!(facing >= 0.5f)) return 0;
    float n[3] = { na[0] + s * nb[0], na[1] + s * nb[1], na[2] + s * nb[2] };
    float u[3], v[3], l = sqrtf(dot3(n, n));
    for (unsigned c = 0; c < 3; ++c) n[c] /= l;
    unsigned k = 0;
    if (fabsf(n[1]) < fabsf(n[k])) k = 1;
    if (fabsf(n[2]) < fabsf(n[k])) k = 2;
    unsigned i1 = (k + 1) % 3, i2 = (k + 2) % 3;
    l = sqrtf(n[i1] * n[i1] + n[i2] * n[i2]);
    u[0] = u[1] = u[2] = 0.0f;
    u[i1] = -n[i2] / l;
    u[i2] = n[i1] / l;
    v[0] = n[1] * u[2] - n[2] * u[1];
    v[1] = n[2] * u[0] - n[0] * u[2];
    v[2] = n[0] * u[1] - n[1] * u[0];
    float t[2][3][3];
    for (unsigned i = 0; i < 3; ++i) {
        float p[3], q[3];
        for (unsigned c = 0; c < 3; ++c) {
            p[c] = a[i][c] - a[0][c];
            q[c] = b[i][c] - a[0][c];
        }
        t[0][i][0] = dot3(p, u);
        t[0][i][1] = dot3(p, v);
        t[0][i][2] = dot3(p, n);
        t[1][i][0] = dot3(q, u);
        t[1][i][1] = dot3(q, v);
        t[1][i][2] = dot3(q, n);
    }
    // Separating axes from all six triangle edges in the shared plane.
    for (unsigned e = 0; e < 6; ++e) {
        const float *p = t[e / 3][e % 3];
        const float *q = t[e / 3][(e + 1) % 3];
        float x = p[1] - q[1], y = q[0] - p[0];
        float lo[2] = { 1.e30f, 1.e30f }, hi[2] = { -1.e30f, -1.e30f };
        l = sqrtf(x * x + y * y);
        if (!(l > 0.0f)) return 0;
        for (unsigned i = 0; i < 6; ++i) {
            float d = (t[i / 3][i % 3][0] * x + t[i / 3][i % 3][1] * y) / l;
            if (d < lo[i / 3]) lo[i / 3] = d;
            if (d > hi[i / 3]) hi[i / 3] = d;
        }
        float narrow = 0.25f * fminf(hi[0] - lo[0], hi[1] - lo[1]);
        if (fminf(hi[0], hi[1]) - fmaxf(lo[0], lo[1])
            <= fminf(touch, narrow))
            return 0;
    }
    // Clip triangle a against the edges of b and bound the height difference
    // at the corners of the shared area.
    float poly[2][9][2];
    int m = 3, cur = 0;
    for (unsigned i = 0; i < 3; ++i) {
        poly[0][i][0] = t[0][i][0];
        poly[0][i][1] = t[0][i][1];
    }
    float turn = (t[1][1][0] - t[1][0][0]) * (t[1][2][1] - t[1][0][1])
        - (t[1][1][1] - t[1][0][1]) * (t[1][2][0] - t[1][0][0]);
    turn = turn < 0.0f ? -1.0f : 1.0f;
    for (unsigned e = 0; e < 3 && m; ++e) {
        const float *o = t[1][e];
        const float *w = t[1][(e + 1) % 3];
        float dx = (w[0] - o[0]) * turn, dy = (w[1] - o[1]) * turn;
        int next = cur ^ 1;
        int c = 0;
        for (int i = 0; i < m; ++i) {
            const float *p = poly[cur][i];
            const float *q = poly[cur][(i + 1) % m];
            float dp = dx * (p[1] - o[1]) - dy * (p[0] - o[0]);
            float dq = dx * (q[1] - o[1]) - dy * (q[0] - o[0]);
            if (dp >= 0.0f) {
                poly[next][c][0] = p[0];
                poly[next][c][1] = p[1];
                ++c;
            }
            if ((dp >= 0.0f) != (dq >= 0.0f) && c < 9) {
                float f = dp / (dp - dq);
                poly[next][c][0] = p[0] + f * (q[0] - p[0]);
                poly[next][c][1] = p[1] + f * (q[1] - p[1]);
                ++c;
            }
            if (c == 9) return 1;
        }
        m = c;
        cur = next;
    }
    float lo = 1.e30f, hi = -1.e30f;
    for (int i = 0; i < m; ++i) {
        const float *p = poly[cur][i];
        float d = plane_height(t[1], p[0], p[1])
            - plane_height(t[0], p[0], p[1]);
        if (!(d == d)) return 1;
        if (d < lo) lo = d;
        if (d > hi) hi = d;
    }
    return !m || (lo <= gap && hi >= -gap);
}

static int runs_overlap(const LabFsScratch *sc, uint32_t q, uint32_t r,
    LabFsSurface *sf) {
    uint32_t q0 = q ? sc->run_end[q - 1] : 0;
    uint32_t q1 = sc->run_end[q];
    uint32_t r0 = r ? sc->run_end[r - 1] : 0;
    uint32_t r1 = sc->run_end[r];
    for (uint32_t i = q0; i < q1; ++i) {
        const float (*a)[3] = (const float (*)[3])sc->tri_pos[i];
        const float *na = sc->tri_nrm[i];
        if (!sf->left) return 1;
        --sf->left;
        if (dot3(na, na) == 0.0f || !lab_fs_tri_box_meets(a, sc->box[r], sf->gap))
            continue;
        float box[6];
        for (unsigned c = 0; c < 3; ++c) {
            box[c] = fminf(a[0][c], fminf(a[1][c], a[2][c]));
            box[3 + c] = fmaxf(a[0][c], fmaxf(a[1][c], a[2][c]));
        }
        if (sf->left < r1 - r0) {
            sf->left = 0;
            return 1;
        }
        sf->left -= r1 - r0;
        for (uint32_t j = r0; j < r1; ++j) {
            const float (*b)[3] = (const float (*)[3])sc->tri_pos[j];
            const float *nb = sc->tri_nrm[j];
            if (dot3(nb, nb) != 0.0f
                && lab_fs_tri_box_meets(b, box, sf->gap)
                && lab_fs_tris_overlap(a, b, na, nb, sf->touch, sf->gap,
                    sf->both_sides))
                return 1;
        }
    }
    return 0;
}

static int run_after(const LabFsScratch *sc, uint32_t q, uint32_t r,
    uint32_t lay, float eps, LabFsSurface *sf) {
    if (sc->run_layer[q] + 1 <= lay) return 0;
    if (sc->run_comp[q] == sc->run_comp[r]) return 0;
    if (sf)
        return lab_fs_boxes_near(sc->box[r], sc->box[q], eps)
            && runs_overlap(sc, q, r, sf);
    return lab_fs_boxes_meet(sc->box[r], sc->box[q], eps);
}

uint32_t lab_fs_layer_runs(LabFsScratch *sc, uint32_t nruns,
    const float all[6], float eps, LabFsSurface *sf, int *out_monotonic) {
    if (!sc || !all || !out_monotonic || !nruns || nruns > sc->run_cap)
        return 0;
    const float (*box)[6] = sc->box;
    uint32_t *layer = sc->run_layer;
    uint32_t max_layer = 0;
    int mono = 1;

    if (nruns <= LAB_FS_GRID_THRESHOLD) {
        for (uint32_t r = 0; r < nruns; ++r) {
            uint32_t lay = 0;
            for (uint32_t q = 0; q < r; ++q)
                if (run_after(sc, q, r, lay, eps, sf)) lay = layer[q] + 1;
            layer[r] = lay;
            if (r && lay < layer[r - 1]) mono = 0;
            if (lay > max_layer) max_layer = lay;
        }
        *out_monotonic = mono;
        return max_layer + 1;
    }

    float cell = fmaxf(all[3] - all[0],
        fmaxf(all[4] - all[1], all[5] - all[2])) / 8.0f;
    int dim[3] = { 1, 1, 1 };
    if (cell > 1.e-6f) {
        for (;;) {
            uint32_t cells = 1;
            for (unsigned c = 0; c < 3; ++c) {
                dim[c] = 1 + (int)((all[3 + c] - all[c]) / cell);
                cells *= (uint32_t)dim[c];
            }
            if (cells * 8 > LAB_FS_GRID_CELLS || cell * 0.5f <= 1.e-6f)
                break;
            cell *= 0.5f;
        }
    } else {
        cell = 1.0f;
    }
    uint32_t ncells = (uint32_t)dim[0] * (uint32_t)dim[1]
        * (uint32_t)dim[2];
    if (!grow_u32(&sc->g_head, &sc->ghead_cap, ncells)) return 0;
    uint32_t *heads = sc->g_head;
    memset(heads, 0xff, sizeof(*heads) * ncells);
    uint32_t overflow = UINT32_MAX;
    uint32_t gused = 0;
    memset(sc->run_stamp, 0, sizeof(*sc->run_stamp) * nruns);
    uint32_t *stamp = sc->run_stamp;

    for (uint32_t r = 0; r < nruns; ++r) {
        int lo[3], hi[3];
        for (unsigned c = 0; c < 3; ++c) {
            lo[c] = (int)floorf((box[r][c] - eps - all[c]) / cell);
            hi[c] = (int)floorf((box[r][3 + c] + eps - all[c]) / cell);
            lo[c] = lo[c] < 0 ? 0 : lo[c] >= dim[c] ? dim[c] - 1 : lo[c];
            hi[c] = hi[c] < lo[c] ? lo[c]
                : hi[c] >= dim[c] ? dim[c] - 1 : hi[c];
        }
        uint32_t lay = 0;
        for (uint32_t ni = overflow; ni != UINT32_MAX; ni = sc->g_next[ni]) {
            uint32_t q = sc->g_run[ni];
            if (run_after(sc, q, r, lay, eps, sf)) lay = layer[q] + 1;
        }
        for (int z = lo[2]; z <= hi[2]; ++z)
            for (int y = lo[1]; y <= hi[1]; ++y)
                for (int x = lo[0]; x <= hi[0]; ++x)
                    for (uint32_t ni = heads[(uint32_t)(z * dim[1] + y)
                             * (uint32_t)dim[0] + (uint32_t)x];
                         ni != UINT32_MAX; ni = sc->g_next[ni]) {
                        uint32_t q = sc->g_run[ni];
                        if (stamp[q] == r + 1) continue;
                        stamp[q] = r + 1;
                        if (run_after(sc, q, r, lay, eps, sf))
                            lay = layer[q] + 1;
                    }
        layer[r] = lay;
        if (r && lay < layer[r - 1]) mono = 0;
        if (lay > max_layer) max_layer = lay;

        int cells = (hi[0] - lo[0] + 1) * (hi[1] - lo[1] + 1)
            * (hi[2] - lo[2] + 1);
        if (!ensure_gnode(sc, gused
                + (cells > LAB_FS_OVERFLOW_CELLS ? 1 : (uint32_t)cells)))
            return 0;
        if (cells > LAB_FS_OVERFLOW_CELLS) {
            sc->g_run[gused] = r;
            sc->g_next[gused] = overflow;
            overflow = gused++;
            continue;
        }
        for (int z = lo[2]; z <= hi[2]; ++z)
            for (int y = lo[1]; y <= hi[1]; ++y)
                for (int x = lo[0]; x <= hi[0]; ++x) {
                    uint32_t *head = &heads[(uint32_t)(z * dim[1] + y)
                        * (uint32_t)dim[0] + (uint32_t)x];
                    sc->g_run[gused] = r;
                    sc->g_next[gused] = *head;
                    *head = gused++;
                }
    }
    *out_monotonic = mono;
    return max_layer + 1;
}

int lab_fs_build_layers(LabFsScratch *sc, uint32_t nruns, uint32_t nlayers,
    int monotonic, int itype, uint32_t *out_ends, size_t *out_bytes) {
    if (!sc || !out_ends || !out_bytes || itype < 0 || itype > 2) return 0;
    if (!nlayers || nlayers > LAB_FS_MAX_LAYERS) return 0;
    if (!nruns || nruns > sc->run_cap) return 0;
    if (monotonic) {
        for (uint32_t l = 0; l < nlayers; ++l) out_ends[l] = 0;
        for (uint32_t r = 0; r < nruns; ++r)
            out_ends[sc->run_layer[r]] = sc->run_end[r];
        for (uint32_t l = 1; l < nlayers; ++l)
            if (out_ends[l] < out_ends[l - 1])
                out_ends[l] = out_ends[l - 1];
        *out_bytes = 0;
        return 1;
    }
    if (!sc->layer_cnt) {
        sc->layer_cnt = (uint32_t *)malloc(sizeof(*sc->layer_cnt)
            * LAB_FS_MAX_LAYERS);
        sc->layer_cur = (uint32_t *)malloc(sizeof(*sc->layer_cur)
            * LAB_FS_MAX_LAYERS);
        if (!sc->layer_cnt || !sc->layer_cur) return 0;
    }
    uint32_t *cnt = sc->layer_cnt, *cur = sc->layer_cur;
    memset(cnt, 0, sizeof(*cnt) * nlayers);
    for (uint32_t r = 0, start = 0; r < nruns; start = sc->run_end[r++]) {
        uint32_t l = sc->run_layer[r];
        if (l >= nlayers) return 0;
        cnt[l] += sc->run_end[r] - start;
    }
    uint32_t off = 0;
    for (uint32_t l = 0; l < nlayers; ++l) {
        cur[l] = off;
        off += cnt[l];
        out_ends[l] = off;
    }
    size_t elem = itype == 2 ? 4 : 2;
    size_t bytes = (size_t)off * 3 * elem;
    if (!ensure_reord(sc, bytes)) return 0;
    const uint32_t *ix = sc->ix;
    if (elem == 2) {
        uint16_t *dst = (uint16_t *)sc->reord;
        for (uint32_t r = 0, start = 0; r < nruns; start = sc->run_end[r++]) {
            uint32_t l = sc->run_layer[r];
            uint32_t ntri_r = sc->run_end[r] - start;
            uint32_t d = cur[l] * 3, s = start * 3, m = ntri_r * 3;
            for (uint32_t i = 0; i < m; ++i)
                dst[d + i] = (uint16_t)ix[s + i];
            cur[l] += ntri_r;
        }
    } else {
        uint32_t *dst = (uint32_t *)sc->reord;
        for (uint32_t r = 0, start = 0; r < nruns; start = sc->run_end[r++]) {
            uint32_t l = sc->run_layer[r];
            uint32_t ntri_r = sc->run_end[r] - start;
            memcpy(dst + cur[l] * 3, ix + start * 3,
                (size_t)ntri_r * 3 * sizeof(*dst));
            cur[l] += ntri_r;
        }
    }
    *out_bytes = bytes;
    return 1;
}
