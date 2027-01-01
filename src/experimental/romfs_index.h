#ifndef LAB_ROMFS_INDEX_H
#define LAB_ROMFS_INDEX_H

#include "resource_cache.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for a synthetic ROMFS resource index that becomes stale when
// the backing source generation changes, based on the ROMFS index invalidation
// test pattern from TOTKDroid (MIT own code). It is not the private 1.4.3
// layout, a filesystem parser or a runtime loader.
enum {
    LAB_ROMFS_MAX_FILES = 16,
    LAB_ROMFS_MAX_PATH = 31,
    LAB_ROMFS_MAX_DATA = 64,
};

typedef struct {
    char path[LAB_ROMFS_MAX_PATH + 1];
    uint32_t offset;
    uint32_t size;
    uint64_t checksum;
} LabRomfsEntry;

typedef struct {
    const char *path;
    uint32_t offset;
    uint32_t size;
} LabRomfsSourceEntry;

typedef struct {
    bool built;
    uint64_t generation;
    uint32_t count;
    LabRomfsEntry entries[LAB_ROMFS_MAX_FILES];
    unsigned builds;
    LabResourceCache cache;
} LabRomfsIndex;

typedef enum {
    LAB_ROMFS_OK,
    LAB_ROMFS_INVALID,
    LAB_ROMFS_STALE,
    LAB_ROMFS_NOT_FOUND,
    LAB_ROMFS_CORRUPT,
} LabRomfsResult;

// FNV-1a over bytes, used to bind each indexed entry to the backing data.
uint64_t lab_romfs_checksum(const uint8_t *data, size_t size);

// Build the index from synthetic source entries over the backing bytes.
// Paths are bounded to 31 bytes and unique, sizes are nonzero and bounded,
// ranges fit the backing bytes and do not overlap. A rejected build clears any
// previous index.
LabRomfsResult lab_romfs_index_build(LabRomfsIndex *index,
    const uint8_t *backing, size_t backing_size, uint64_t generation,
    const LabRomfsSourceEntry *sources, uint32_t source_count);

// Read one indexed resource. A different active generation returns STALE and
// leaves outputs cleared. Backing bytes that no longer match the indexed
// checksum return CORRUPT.
LabRomfsResult lab_romfs_index_read(const LabRomfsIndex *index,
    const uint8_t *backing, size_t backing_size, uint64_t active_generation,
    const char *path, uint8_t *out, size_t out_capacity, size_t *out_bytes);

// Cached reads use the index generation as the cache identity. Rebuild and
// invalidation discard all cached data. Set the budget with
// lab_resource_cache_reclaim(&index->cache, bytes) after each build.
LabRomfsResult lab_romfs_index_read_cached(LabRomfsIndex *index,
    const uint8_t *backing, size_t backing_size, uint64_t active_generation,
    const char *path, uint8_t *out, size_t out_capacity, size_t *out_bytes);

// Drop the built index so a later read requires a rebuild.
LabRomfsResult lab_romfs_index_invalidate(LabRomfsIndex *index);

#endif
