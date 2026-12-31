#include "gob_deswizzle.h"

#include <stddef.h>

static uint32_t max_mip_levels(uint32_t wb, uint32_t hb) {
    uint32_t dim = wb > hb ? wb : hb;
    uint32_t count = 1;
    while (dim > 1) {
        dim >>= 1;
        count++;
    }
    return count;
}

static bool strip_values(uint32_t wb, uint32_t bpb, uint32_t bh_log2,
    uint64_t *gob_cols, uint64_t *strip_rows, uint64_t *strip_bytes) {
    uint64_t row_bytes = (uint64_t)wb * bpb;
    if (row_bytes == 0 || row_bytes > UINT64_MAX - (LAB_GOB_GOB_ROW_BYTES - 1))
        return false;
    *gob_cols = (row_bytes + (LAB_GOB_GOB_ROW_BYTES - 1)) / LAB_GOB_GOB_ROW_BYTES;
    *strip_rows = (uint64_t)LAB_GOB_GOB_ROWS << bh_log2;
    if (*strip_rows > UINT64_MAX / LAB_GOB_GOB_BYTES) return false;
    uint64_t bytes_per_strip = (uint64_t)LAB_GOB_GOB_BYTES << bh_log2;
    if (*gob_cols > UINT64_MAX / bytes_per_strip) return false;
    *strip_bytes = *gob_cols * bytes_per_strip;
    return true;
}

LabGobResult lab_gob_layout(uint32_t wb, uint32_t hb, uint32_t bpb,
    uint32_t levels, uint32_t bh_log2, LabGobLayout *out) {
    if (!out) return LAB_GOB_INVALID;
    if (wb == 0 || hb == 0 || bpb == 0 || bpb > LAB_GOB_MAX_BLOCK_BYTES
        || levels == 0 || levels > LAB_GOB_MAX_LEVELS
        || bh_log2 > LAB_GOB_MAX_BLOCK_HEIGHT_LOG2)
        return LAB_GOB_INVALID;
    if (levels > max_mip_levels(wb, hb)) return LAB_GOB_INVALID;
    LabGobLayout layout;
    layout.levels = levels;
    layout.bpb = bpb;
    layout.layer_bytes = 0;
    uint64_t offset = 0;
    for (uint32_t i = 0; i < levels; i++) {
        uint32_t lwb = wb >> i;
        uint32_t lhb = hb >> i;
        if (lwb == 0) lwb = 1;
        if (lhb == 0) lhb = 1;
        uint64_t gob_cols = 0, strip_rows = 0, strip_bytes = 0;
        if (!strip_values(lwb, bpb, bh_log2, &gob_cols, &strip_rows, &strip_bytes))
            return LAB_GOB_INVALID;
        uint64_t strips = ((uint64_t)lhb + strip_rows - 1) / strip_rows;
        if (strips > UINT64_MAX / strip_bytes) return LAB_GOB_INVALID;
        uint64_t bytes = strips * strip_bytes;
        if (i != 0) {
            uint64_t end = offset + layout.level[i - 1].bytes;
            if (end < offset || end > UINT64_MAX - (LAB_GOB_ALIGN - 1))
                return LAB_GOB_INVALID;
            offset = (end + LAB_GOB_ALIGN - 1) / LAB_GOB_ALIGN * LAB_GOB_ALIGN;
        }
        layout.level[i] = (LabGobLevel){offset, lwb, lhb, bh_log2, bytes};
        if (i == levels - 1) layout.layer_bytes = offset + bytes;
        (void)gob_cols;
    }
    *out = layout;
    return LAB_GOB_OK;
}

LabGobResult lab_gob_deswizzle(const uint8_t *src, uint8_t *dst, uint32_t wb,
    uint32_t rows, uint32_t bpb, uint32_t bh_log2) {
    if (!src || !dst || wb == 0 || rows == 0 || bpb == 0
        || bpb > LAB_GOB_MAX_BLOCK_BYTES
        || bh_log2 > LAB_GOB_MAX_BLOCK_HEIGHT_LOG2)
        return LAB_GOB_INVALID;
    uint64_t gob_cols = 0, strip_rows = 0, strip_bytes = 0;
    if (!strip_values(wb, bpb, bh_log2, &gob_cols, &strip_rows, &strip_bytes))
        return LAB_GOB_INVALID;
    uint64_t row_bytes = (uint64_t)wb * bpb;
    for (uint32_t y = 0; y < rows; y++) {
        uint64_t strip = y / strip_rows;
        uint32_t in_strip = (uint32_t)(y % strip_rows);
        uint64_t gy = in_strip / LAB_GOB_GOB_ROWS;
        uint64_t yr = in_strip % LAB_GOB_GOB_ROWS;
        uint64_t strip_base = strip * strip_bytes;
        for (uint64_t byte_x = 0; byte_x < row_bytes; byte_x++) {
            uint64_t gx = byte_x / LAB_GOB_GOB_ROW_BYTES;
            uint64_t within = byte_x % LAB_GOB_GOB_ROW_BYTES;
            uint64_t gob = gy * gob_cols + gx;
            uint64_t source = strip_base + gob * LAB_GOB_GOB_BYTES
                + yr * LAB_GOB_GOB_ROW_BYTES + within;
            dst[(size_t)y * (size_t)row_bytes + (size_t)byte_x] = src[(size_t)source];
        }
    }
    (void)strip_bytes;
    return LAB_GOB_OK;
}
