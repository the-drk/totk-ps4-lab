#ifndef LAB_TEXTURE_CACHE_H
#define LAB_TEXTURE_CACHE_H

#include <stdbool.h>
#include <stdint.h>

// Bounded cache for the synthetic texture replay probe. Tracks dirty
// rectangles and in-flight ownership separately from Vulkan objects.
// Callers serialize cache operations.
enum {
    LAB_TEXTURE_CACHE_SLOTS = 4,
    LAB_TEXTURE_MAX_RECTS = 2,
    LAB_TEXTURE_MAX_DIM = 4096,
    LAB_TEXTURE_FORMAT_MAX = 3,
};

typedef enum {
    LAB_TEXTURE_OK,
    LAB_TEXTURE_INVALID,
    LAB_TEXTURE_NOT_FOUND,
    LAB_TEXTURE_BUSY,
    LAB_TEXTURE_FULL,
    LAB_TEXTURE_PENDING,
} LabTextureResult;

typedef struct {
    uint32_t x, y, w, h;
} LabTextureRect;

typedef struct {
    bool used;
    bool resident;
    bool in_flight;
    uintptr_t address;
    uint32_t width, height, format;
    uint64_t order;
    bool dirty_full;
    uint32_t dirty_count;
    LabTextureRect dirty[LAB_TEXTURE_MAX_RECTS];
    uint64_t invalidations;
} LabTextureEntry;

typedef struct {
    LabTextureEntry entries[LAB_TEXTURE_CACHE_SLOTS];
    uint64_t next_order;
    uint64_t invalidations, evictions, dirty_merges, uploads;
} LabTextureCache;

void lab_texture_cache_init(LabTextureCache *cache);

// Find or create the entry for a guest texture. A changed geometry or format
// invalidates the old entry unless its GPU copy is in flight. Replacing a busy
// entry fails. Eviction picks the oldest idle entry and fails when none exists.
LabTextureResult lab_texture_cache_acquire(LabTextureCache *cache,
    uintptr_t address, uint32_t width, uint32_t height, uint32_t format,
    LabTextureEntry **out);

// Mark the guest dirty rectangle. Touching or overlapping dirty rectangles
// merge into their bounding box. A full-texture store marks a full upload as
// pending. Stores are allowed while the GPU copy is in flight so the next
// upload tracks guest writes that arrive during use. Out-of-range rectangles
// and unknown addresses fail without changing state.
LabTextureResult lab_texture_cache_store(LabTextureCache *cache,
    uintptr_t address, const LabTextureRect *rect);

// Return pending dirty rectangles for upload and clear them. A clean resident
// entry returns count 0. Uploading while the GPU copy is in flight fails.
LabTextureResult lab_texture_cache_upload(LabTextureCache *cache,
    uintptr_t address, LabTextureRect *rects, uint32_t capacity,
    uint32_t *count);

// Inspect the pending upload without changing residency or dirty state.
// Serialize changes to the selected entry from plan through submission.
LabTextureResult lab_texture_cache_plan_upload(LabTextureCache *cache,
    uintptr_t address, LabTextureRect *rects, uint32_t capacity, uint32_t *count);

// After successful GPU submission, commit the planned upload and mark it
// in flight. Discard a failed submission without calling this function.
LabTextureResult lab_texture_cache_submit_upload(LabTextureCache *cache, uintptr_t address);

// Mark the GPU copy in use or released. Begin requires a clean resident copy.
LabTextureResult lab_texture_cache_begin_use(LabTextureCache *cache,
    uintptr_t address);
LabTextureResult lab_texture_cache_end_use(LabTextureCache *cache,
    uintptr_t address);

// Invalidate and remove an idle entry. An in-flight entry cannot be released.
LabTextureResult lab_texture_cache_release(LabTextureCache *cache,
    uintptr_t address);

#endif
