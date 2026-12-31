#include "pipeline_cache_file.h"

#include <string.h>

static void put32(uint8_t *out, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out[i] = (uint8_t)(value >> (8 * i));
}

static uint32_t get32(const uint8_t *in) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= (uint32_t)in[i] << (8 * i);
    return value;
}

static void put64(uint8_t *out, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) out[i] = (uint8_t)(value >> (8 * i));
}

static uint64_t get64(const uint8_t *in) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= (uint64_t)in[i] << (8 * i);
    return value;
}

uint64_t lab_pipeline_cache_checksum(const uint8_t *data, size_t size) {
    uint64_t hash = UINT64_C(1469598103934665603);
    if (!data) return 0;
    for (size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

size_t lab_pipeline_cache_encode(uint8_t *out, size_t out_capacity,
    const LabPipelineCacheIdentity *identity, const uint8_t *blob, size_t blob_bytes) {
    if (!out || !identity || !blob || !blob_bytes
        || blob_bytes > LAB_PIPELINE_CACHE_MAX_BLOB
        || out_capacity < LAB_PIPELINE_CACHE_HEADER_BYTES
        || out_capacity - LAB_PIPELINE_CACHE_HEADER_BYTES < blob_bytes) return 0;
    memset(out, 0, LAB_PIPELINE_CACHE_HEADER_BYTES);
    put32(out + 0, LAB_PIPELINE_CACHE_MAGIC);
    put32(out + 4, LAB_PIPELINE_CACHE_VERSION);
    put32(out + 8, LAB_PIPELINE_CACHE_HEADER_BYTES);
    put32(out + 12, (uint32_t)blob_bytes);
    put64(out + 16, identity->build);
    put64(out + 24, identity->driver);
    put64(out + 32, identity->gpu);
    put64(out + 40, lab_pipeline_cache_checksum(blob, blob_bytes));
    put64(out + 48, lab_pipeline_cache_checksum(out, 48));
    memcpy(out + LAB_PIPELINE_CACHE_HEADER_BYTES, blob, blob_bytes);
    return LAB_PIPELINE_CACHE_HEADER_BYTES + blob_bytes;
}

static LabPipelineCacheResult fail(const uint8_t **blob, size_t *blob_bytes,
    LabPipelineCacheResult result) {
    if (blob) *blob = NULL;
    if (blob_bytes) *blob_bytes = 0;
    return result;
}

LabPipelineCacheResult lab_pipeline_cache_decode(const uint8_t *data, size_t size,
    const LabPipelineCacheIdentity *identity,
    const uint8_t **blob, size_t *blob_bytes) {
    if (!data || !identity || !blob || !blob_bytes)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_INVALID);
    if (size < LAB_PIPELINE_CACHE_HEADER_BYTES)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_TRUNCATED);
    if (get32(data) != LAB_PIPELINE_CACHE_MAGIC)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_BAD_MAGIC);
    if (get32(data + 4) != LAB_PIPELINE_CACHE_VERSION)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_BAD_VERSION);
    if (get32(data + 8) != LAB_PIPELINE_CACHE_HEADER_BYTES)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_BAD_HEADER);
    if (get64(data + 48) != lab_pipeline_cache_checksum(data, 48))
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_BAD_HEADER);
    uint32_t bytes = get32(data + 12);
    if (!bytes || bytes > LAB_PIPELINE_CACHE_MAX_BLOB)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_BAD_LENGTH);
    if (size < LAB_PIPELINE_CACHE_HEADER_BYTES + (size_t)bytes)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_TRUNCATED);
    if (size != LAB_PIPELINE_CACHE_HEADER_BYTES + (size_t)bytes)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_BAD_LENGTH);
    if (get64(data + 16) != identity->build)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_STALE_BUILD);
    if (get64(data + 24) != identity->driver)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_STALE_DRIVER);
    if (get64(data + 32) != identity->gpu)
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_STALE_GPU);
    const uint8_t *payload = data + LAB_PIPELINE_CACHE_HEADER_BYTES;
    if (get64(data + 40) != lab_pipeline_cache_checksum(payload, bytes))
        return fail(blob, blob_bytes, LAB_PIPELINE_CACHE_BAD_BLOB);
    *blob = payload;
    *blob_bytes = bytes;
    return LAB_PIPELINE_CACHE_OK;
}
