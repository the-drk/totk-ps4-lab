#ifndef LAB_NVN_TEXTURE_LIFETIME_H
#define LAB_NVN_TEXTURE_LIFETIME_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for shared NVN texture lifetime. Guest objects share one host
// texture by description, descriptor slots hold their own references, shallow
// guest copies do not add references, and a released texture waits for a
// deferred frame before it is destroyed. This is a synthetic lifetime model
// based on the TOTKDroid test pattern, not the NVN object layout or a renderer.
enum {
    LAB_NVN_MAX_TEXTURES = 4,
    LAB_NVN_MAX_OBJECTS = 4,
    LAB_NVN_MAX_SLOTS = 4,
    LAB_NVN_MAX_POOLS = 2,
    LAB_NVN_DEFERRED_FRAMES = 2,
    LAB_NVN_MAX_DIMENSION = 4096,
    LAB_NVN_MAX_LAYERS = 4,
};

typedef enum {
    LAB_NVN_OK,
    LAB_NVN_INVALID,
    LAB_NVN_FULL,
    LAB_NVN_NOT_READY,
} LabNvnResult;

typedef struct {
    uint32_t width, height, format, layers;
} LabNvnTextureDesc;

typedef struct {
    bool used;
    bool mapped;
    bool is_virtual;
    uint64_t storage;
    uint64_t size;
} LabNvnPool;

typedef struct {
    bool used;
    uint32_t refs;
    uint32_t owners;
    bool finalized;
    uint64_t retire_frame;
    LabNvnTextureDesc desc;
} LabNvnTexture;

typedef struct {
    bool used;
    bool finalized;
    uint32_t texture;
    LabNvnTextureDesc desc;
} LabNvnObject;

typedef struct {
    bool used;
    uint32_t texture;
} LabNvnSlot;

typedef struct {
    LabNvnPool pools[LAB_NVN_MAX_POOLS];
    LabNvnTexture textures[LAB_NVN_MAX_TEXTURES];
    LabNvnObject objects[LAB_NVN_MAX_OBJECTS];
    LabNvnSlot slots[LAB_NVN_MAX_SLOTS];
    uint64_t frame;
    uint64_t destroys;
    uint64_t retired;
} LabNvnState;

void lab_nvn_init(LabNvnState *state);

// Create a mapped physical pool or an unmapped virtual pool.
LabNvnResult lab_nvn_pool_create(LabNvnState *state, uint64_t storage,
    uint64_t size, uint32_t *index);
LabNvnResult lab_nvn_pool_create_virtual(LabNvnState *state, uint64_t size,
    uint32_t *index);

// Alias a virtual pool to a range of a mapped physical pool. The bytes must
// match the virtual pool size and fit in the physical pool. A rejected map
// leaves the old alias unchanged.
LabNvnResult lab_nvn_pool_map_virtual(LabNvnState *state,
    uint32_t virtual_index, uint32_t physical_index, uint64_t offset,
    uint64_t bytes);

// Initialize or reinitialize a guest object from a description and a mapped
// pool range. A same-description reinitialization keeps its texture. A changed
// description releases the old owner reference and acquires a new texture.
LabNvnResult lab_nvn_object_init(LabNvnState *state, uint32_t object_index,
    const LabNvnTextureDesc *desc, uint32_t pool_index, uint64_t offset,
    uint64_t bytes);

// Make a shallow guest copy of an active object without adding references.
LabNvnResult lab_nvn_object_copy(LabNvnState *state, uint32_t source_index,
    uint32_t copy_index);

// Remove one owner reference and clear the guest object. Finalizing a shallow
// copy after its texture is already finalized only clears that copy.
LabNvnResult lab_nvn_object_finalize(LabNvnState *state, uint32_t object_index);

// Bind a descriptor slot to an active object's texture. Re-registering the
// same texture does not add another reference. Replacing or clearing a slot
// releases its old reference.
LabNvnResult lab_nvn_slot_register(LabNvnState *state, uint32_t slot_index,
    uint32_t object_index);
LabNvnResult lab_nvn_slot_clear(LabNvnState *state, uint32_t slot_index);

// Advance frames and destroy textures whose deferred release has elapsed.
void lab_nvn_advance_frame(LabNvnState *state, uint32_t frames);

const LabNvnTexture *lab_nvn_object_texture(const LabNvnState *state,
    uint32_t object_index);

#endif
