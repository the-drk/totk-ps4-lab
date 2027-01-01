#include "romfs_index.h"

#include <string.h>

uint64_t lab_romfs_checksum(const uint8_t *data, size_t size) {
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static void clear_index(LabRomfsIndex *index) {
    index->built = false;
    index->generation = 0;
    index->count = 0;
    memset(index->entries, 0, sizeof(index->entries));
}

static bool overlaps(uint32_t a_offset, uint32_t a_size,
    uint32_t b_offset, uint32_t b_size) {
    return a_offset < b_offset + b_size && b_offset < a_offset + a_size;
}

static bool valid_path(const char *path) {
    if (!path) return false;
    size_t length = strlen(path);
    return length > 0 && length <= LAB_ROMFS_MAX_PATH;
}

LabRomfsResult lab_romfs_index_build(LabRomfsIndex *index,
    const uint8_t *backing, size_t backing_size, uint64_t generation,
    const LabRomfsSourceEntry *sources, uint32_t source_count) {
    if (!index) return LAB_ROMFS_INVALID;
    clear_index(index);
    if (!backing || !sources || source_count == 0
        || source_count > LAB_ROMFS_MAX_FILES || generation == 0)
        return LAB_ROMFS_INVALID;
    for (uint32_t i = 0; i < source_count; ++i) {
        const LabRomfsSourceEntry *source = &sources[i];
        if (!valid_path(source->path) || source->size == 0
            || source->size > LAB_ROMFS_MAX_DATA
            || source->offset > backing_size
            || source->size > backing_size - source->offset)
            return LAB_ROMFS_INVALID;
        for (uint32_t j = 0; j < i; ++j) {
            if (strcmp(sources[j].path, source->path) == 0
                || overlaps(sources[j].offset, sources[j].size,
                    source->offset, source->size))
                return LAB_ROMFS_INVALID;
        }
        LabRomfsEntry *entry = &index->entries[i];
        memcpy(entry->path, source->path, strlen(source->path) + 1);
        entry->offset = source->offset;
        entry->size = source->size;
        entry->checksum = lab_romfs_checksum(backing + source->offset, source->size);
    }
    index->generation = generation;
    index->count = source_count;
    index->built = true;
    ++index->builds;
    return LAB_ROMFS_OK;
}

static const LabRomfsEntry *find_entry(const LabRomfsIndex *index,
    const char *path) {
    for (uint32_t i = 0; i < index->count; ++i)
        if (strcmp(index->entries[i].path, path) == 0) return &index->entries[i];
    return NULL;
}

LabRomfsResult lab_romfs_index_read(const LabRomfsIndex *index,
    const uint8_t *backing, size_t backing_size, uint64_t active_generation,
    const char *path, uint8_t *out, size_t out_capacity, size_t *out_bytes) {
    if (out_bytes) *out_bytes = 0;
    if (!index || !backing || !path || !out || !out_bytes
        || !valid_path(path) || active_generation == 0)
        return LAB_ROMFS_INVALID;
    if (!index->built) return LAB_ROMFS_INVALID;
    if (index->generation != active_generation) return LAB_ROMFS_STALE;
    const LabRomfsEntry *entry = find_entry(index, path);
    if (!entry) return LAB_ROMFS_NOT_FOUND;
    if (entry->offset > backing_size || entry->size > backing_size - entry->offset)
        return LAB_ROMFS_CORRUPT;
    if (entry->size > out_capacity) return LAB_ROMFS_INVALID;
    if (lab_romfs_checksum(backing + entry->offset, entry->size) != entry->checksum)
        return LAB_ROMFS_CORRUPT;
    memset(out, 0, out_capacity);
    memcpy(out, backing + entry->offset, entry->size);
    *out_bytes = entry->size;
    return LAB_ROMFS_OK;
}

LabRomfsResult lab_romfs_index_invalidate(LabRomfsIndex *index) {
    if (!index || !index->built) return LAB_ROMFS_INVALID;
    clear_index(index);
    return LAB_ROMFS_OK;
}
