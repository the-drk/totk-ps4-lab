#include "nvn_texture_lifetime.h"

#include <stddef.h>
#include <string.h>

static bool desc_valid(const LabNvnTextureDesc *desc) {
    return desc && desc->width > 0 && desc->width <= LAB_NVN_MAX_DIMENSION
        && desc->height > 0 && desc->height <= LAB_NVN_MAX_DIMENSION
        && desc->format != 0 && desc->layers > 0
        && desc->layers <= LAB_NVN_MAX_LAYERS;
}

static bool desc_equal(const LabNvnTextureDesc *a, const LabNvnTextureDesc *b) {
    return a->width == b->width && a->height == b->height
        && a->format == b->format && a->layers == b->layers;
}

static void schedule_retire(LabNvnState *state, LabNvnTexture *texture) {
    if (!texture->used || texture->refs != 0 || texture->retire_frame != 0)
        return;
    texture->retire_frame = state->frame > UINT64_MAX - LAB_NVN_DEFERRED_FRAMES
        ? UINT64_MAX : state->frame + LAB_NVN_DEFERRED_FRAMES;
    state->retired++;
}

static void release_owner(LabNvnState *state, LabNvnTexture *texture) {
    if (texture->owners > 0) {
        texture->owners--;
        if (texture->refs > 0) texture->refs--;
        if (texture->owners == 0) texture->finalized = true;
        schedule_retire(state, texture);
    }
}

static void release_slot(LabNvnState *state, LabNvnTexture *texture) {
    if (texture->refs > 0) texture->refs--;
    schedule_retire(state, texture);
}

static int find_shared_texture(const LabNvnState *state,
    const LabNvnTextureDesc *desc) {
    for (uint32_t i = 0; i < LAB_NVN_MAX_TEXTURES; i++) {
        const LabNvnTexture *texture = &state->textures[i];
        if (texture->used && !texture->finalized
            && desc_equal(&texture->desc, desc))
            return (int)i;
    }
    return -1;
}

static LabNvnResult acquire_texture(LabNvnState *state,
    const LabNvnTextureDesc *desc, uint32_t *out_index) {
    int shared = find_shared_texture(state, desc);
    if (shared >= 0) {
        LabNvnTexture *texture = &state->textures[shared];
        texture->refs++;
        texture->owners++;
        *out_index = (uint32_t)shared;
        return LAB_NVN_OK;
    }
    for (uint32_t i = 0; i < LAB_NVN_MAX_TEXTURES; i++) {
        LabNvnTexture *texture = &state->textures[i];
        if (texture->used) continue;
        memset(texture, 0, sizeof(*texture));
        texture->used = true;
        texture->refs = 1;
        texture->owners = 1;
        texture->desc = *desc;
        *out_index = i;
        return LAB_NVN_OK;
    }
    return LAB_NVN_FULL;
}

void lab_nvn_init(LabNvnState *state) {
    if (state) memset(state, 0, sizeof(*state));
}

static uint32_t next_pool(LabNvnState *state) {
    for (uint32_t i = 0; i < LAB_NVN_MAX_POOLS; i++)
        if (!state->pools[i].used) return i;
    return LAB_NVN_MAX_POOLS;
}

LabNvnResult lab_nvn_pool_create(LabNvnState *state, uint64_t storage,
    uint64_t size, uint32_t *index) {
    if (!state || !index || storage == 0 || size == 0
        || storage > UINT64_MAX - size)
        return LAB_NVN_INVALID;
    uint32_t slot = next_pool(state);
    if (slot == LAB_NVN_MAX_POOLS) return LAB_NVN_FULL;
    state->pools[slot] = (LabNvnPool){
        .used = true,
        .mapped = true,
        .is_virtual = false,
        .storage = storage,
        .size = size,
    };
    *index = slot;
    return LAB_NVN_OK;
}

LabNvnResult lab_nvn_pool_create_virtual(LabNvnState *state, uint64_t size,
    uint32_t *index) {
    if (!state || !index || size == 0) return LAB_NVN_INVALID;
    uint32_t slot = next_pool(state);
    if (slot == LAB_NVN_MAX_POOLS) return LAB_NVN_FULL;
    state->pools[slot] = (LabNvnPool){
        .used = true,
        .mapped = false,
        .is_virtual = true,
        .storage = 0,
        .size = size,
    };
    *index = slot;
    return LAB_NVN_OK;
}

LabNvnResult lab_nvn_pool_map_virtual(LabNvnState *state,
    uint32_t virtual_index, uint32_t physical_index, uint64_t offset,
    uint64_t bytes) {
    if (!state || virtual_index >= LAB_NVN_MAX_POOLS
        || physical_index >= LAB_NVN_MAX_POOLS)
        return LAB_NVN_INVALID;
    LabNvnPool *virtual_pool = &state->pools[virtual_index];
    LabNvnPool *physical_pool = &state->pools[physical_index];
    if (!virtual_pool->used || !virtual_pool->is_virtual
        || !physical_pool->used || !physical_pool->mapped
        || physical_pool->is_virtual)
        return LAB_NVN_INVALID;
    if (bytes == 0 || bytes != virtual_pool->size
        || offset > physical_pool->size
        || bytes > physical_pool->size - offset)
        return LAB_NVN_INVALID;
    virtual_pool->storage = physical_pool->storage + offset;
    virtual_pool->mapped = true;
    return LAB_NVN_OK;
}

LabNvnResult lab_nvn_object_init(LabNvnState *state, uint32_t object_index,
    const LabNvnTextureDesc *desc, uint32_t pool_index, uint64_t offset,
    uint64_t bytes) {
    if (!state || object_index >= LAB_NVN_MAX_OBJECTS || !desc_valid(desc))
        return LAB_NVN_INVALID;
    if (pool_index >= LAB_NVN_MAX_POOLS) return LAB_NVN_INVALID;
    LabNvnPool *pool = &state->pools[pool_index];
    if (!pool->used) return LAB_NVN_INVALID;
    if (!pool->mapped) return LAB_NVN_NOT_READY;
    if (bytes == 0 || offset > pool->size || bytes > pool->size - offset)
        return LAB_NVN_INVALID;
    LabNvnObject *object = &state->objects[object_index];
    if (object->used && object->texture != 0
        && desc_equal(&object->desc, desc))
        return LAB_NVN_OK;

    uint32_t new_index = 0;
    LabNvnResult result = acquire_texture(state, desc, &new_index);
    if (result != LAB_NVN_OK) return result;
    if (object->used && object->texture != 0) {
        LabNvnTexture *old = &state->textures[object->texture - 1];
        if (old->used && !old->finalized) release_owner(state, old);
    }
    object->used = true;
    object->finalized = false;
    object->texture = new_index + 1;
    object->desc = *desc;
    return LAB_NVN_OK;
}

LabNvnResult lab_nvn_object_copy(LabNvnState *state, uint32_t source_index,
    uint32_t copy_index) {
    if (!state || source_index >= LAB_NVN_MAX_OBJECTS
        || copy_index >= LAB_NVN_MAX_OBJECTS)
        return LAB_NVN_INVALID;
    if (source_index == copy_index) return LAB_NVN_INVALID;
    LabNvnObject *source = &state->objects[source_index];
    LabNvnObject *copy = &state->objects[copy_index];
    if (!source->used || source->texture == 0 || copy->used)
        return LAB_NVN_INVALID;
    *copy = *source;
    return LAB_NVN_OK;
}

LabNvnResult lab_nvn_object_finalize(LabNvnState *state, uint32_t object_index) {
    if (!state || object_index >= LAB_NVN_MAX_OBJECTS)
        return LAB_NVN_INVALID;
    LabNvnObject *object = &state->objects[object_index];
    if (!object->used) return LAB_NVN_INVALID;
    if (object->texture != 0) {
        if (object->texture > LAB_NVN_MAX_TEXTURES) return LAB_NVN_INVALID;
        LabNvnTexture *texture = &state->textures[object->texture - 1];
        if (!texture->used) return LAB_NVN_INVALID;
        if (!texture->finalized) release_owner(state, texture);
    }
    object->used = false;
    object->finalized = true;
    object->texture = 0;
    return LAB_NVN_OK;
}

LabNvnResult lab_nvn_slot_register(LabNvnState *state, uint32_t slot_index,
    uint32_t object_index) {
    if (!state || slot_index >= LAB_NVN_MAX_SLOTS
        || object_index >= LAB_NVN_MAX_OBJECTS)
        return LAB_NVN_INVALID;
    LabNvnObject *object = &state->objects[object_index];
    if (!object->used || object->texture == 0) return LAB_NVN_INVALID;
    if (object->texture > LAB_NVN_MAX_TEXTURES) return LAB_NVN_INVALID;
    LabNvnTexture *texture = &state->textures[object->texture - 1];
    if (!texture->used || texture->refs == 0 || texture->finalized)
        return LAB_NVN_INVALID;
    LabNvnSlot *slot = &state->slots[slot_index];
    if (slot->used && slot->texture == object->texture) return LAB_NVN_OK;
    if (slot->used && slot->texture != 0) {
        if (slot->texture > LAB_NVN_MAX_TEXTURES) return LAB_NVN_INVALID;
        release_slot(state, &state->textures[slot->texture - 1]);
    }
    slot->used = true;
    slot->texture = object->texture;
    texture->refs++;
    return LAB_NVN_OK;
}

LabNvnResult lab_nvn_slot_clear(LabNvnState *state, uint32_t slot_index) {
    if (!state || slot_index >= LAB_NVN_MAX_SLOTS) return LAB_NVN_INVALID;
    LabNvnSlot *slot = &state->slots[slot_index];
    if (!slot->used || slot->texture == 0) return LAB_NVN_INVALID;
    if (slot->texture > LAB_NVN_MAX_TEXTURES) return LAB_NVN_INVALID;
    release_slot(state, &state->textures[slot->texture - 1]);
    slot->used = false;
    slot->texture = 0;
    return LAB_NVN_OK;
}

void lab_nvn_advance_frame(LabNvnState *state, uint32_t frames) {
    if (!state) return;
    if (frames > UINT64_MAX - state->frame)
        state->frame = UINT64_MAX;
    else
        state->frame += frames;
    for (uint32_t i = 0; i < LAB_NVN_MAX_TEXTURES; i++) {
        LabNvnTexture *texture = &state->textures[i];
        if (texture->used && texture->refs == 0 && texture->retire_frame != 0
            && texture->retire_frame <= state->frame) {
            texture->used = false;
            texture->retire_frame = 0;
            state->destroys++;
        }
    }
}

const LabNvnTexture *lab_nvn_object_texture(const LabNvnState *state,
    uint32_t object_index) {
    if (!state || object_index >= LAB_NVN_MAX_OBJECTS) return NULL;
    const LabNvnObject *object = &state->objects[object_index];
    if (!object->used || object->texture == 0
        || object->texture > LAB_NVN_MAX_TEXTURES)
        return NULL;
    const LabNvnTexture *texture = &state->textures[object->texture - 1];
    return texture->used ? texture : NULL;
}
