#ifndef LAB_PIPELINE_CACHE_FILE_H
#define LAB_PIPELINE_CACHE_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Lab envelope for opaque pipeline cache bytes from a fixture or a driver.
// Binds the payload to build, driver and GPU identity. The caller validates
// the underlying driver format before passing the bytes to Vulkan.
enum {
    LAB_PIPELINE_CACHE_MAGIC = 0x4C504343u, // "LPCC"
    LAB_PIPELINE_CACHE_VERSION = 1,
    LAB_PIPELINE_CACHE_HEADER_BYTES = 56,
    LAB_PIPELINE_CACHE_MAX_BLOB = 4096,
};

typedef struct {
    uint64_t build;
    uint64_t driver;
    uint64_t gpu;
} LabPipelineCacheIdentity;

typedef enum {
    LAB_PIPELINE_CACHE_OK,
    LAB_PIPELINE_CACHE_INVALID,
    LAB_PIPELINE_CACHE_TRUNCATED,
    LAB_PIPELINE_CACHE_BAD_MAGIC,
    LAB_PIPELINE_CACHE_BAD_VERSION,
    LAB_PIPELINE_CACHE_BAD_HEADER,
    LAB_PIPELINE_CACHE_BAD_LENGTH,
    LAB_PIPELINE_CACHE_STALE_BUILD,
    LAB_PIPELINE_CACHE_STALE_DRIVER,
    LAB_PIPELINE_CACHE_STALE_GPU,
    LAB_PIPELINE_CACHE_BAD_BLOB,
} LabPipelineCacheResult;

// FNV-1a over bytes. Used for the header and blob checksums.
uint64_t lab_pipeline_cache_checksum(const uint8_t *data, size_t size);

// Encode a header and blob into out. Returns the encoded byte count, or zero
// for null pointers, an empty or oversized blob, or insufficient capacity.
size_t lab_pipeline_cache_encode(uint8_t *out, size_t out_capacity,
    const LabPipelineCacheIdentity *identity, const uint8_t *blob, size_t blob_bytes);

// Validate an encoded artifact against the expected build, driver and GPU
// identity. On success blob and blob_bytes point into data. On failure they are
// cleared. The input buffer is not modified.
LabPipelineCacheResult lab_pipeline_cache_decode(const uint8_t *data, size_t size,
    const LabPipelineCacheIdentity *identity,
    const uint8_t **blob, size_t *blob_bytes);

#endif
