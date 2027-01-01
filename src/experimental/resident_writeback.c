#include "resident_writeback.h"

#include <stddef.h>

LabWritebackResult lab_writeback_init(LabWritebackQueue *queue,
    LabWriteback *storage, uint32_t capacity) {
    if (!queue || !storage || capacity == 0
        || capacity > LAB_WRITEBACK_MAX_CAPACITY)
        return LAB_WRITEBACK_INVALID;
    queue->entries = storage;
    queue->capacity = capacity;
    queue->count = 0;
    queue->coalesced = 0;
    return LAB_WRITEBACK_OK;
}

static bool lab_writeback_valid(const LabWritebackQueue *queue,
    const LabWriteback *entry) {
    if (!queue || !entry || !queue->entries || queue->capacity == 0
        || queue->count > queue->capacity || entry->len == 0)
        return false;
    if (entry->addr > UINT64_MAX - entry->len)
        return false;
    return true;
}

static LabWritebackResult lab_writeback_push(LabWritebackQueue *queue,
    const LabWriteback *entry) {
    if (queue->count == queue->capacity) return LAB_WRITEBACK_FULL;
    queue->entries[queue->count++] = *entry;
    return LAB_WRITEBACK_OK;
}

LabWritebackResult lab_writeback_append_resident(LabWritebackQueue *queue,
    const LabWriteback *entry) {
    if (!lab_writeback_valid(queue, entry)) return LAB_WRITEBACK_INVALID;
    for (uint32_t i = queue->count; i > 0; i--) {
        const LabWriteback *prior = &queue->entries[i - 1];
        if (prior->seq != entry->seq) break;
        if (prior->src == entry->src && prior->addr == entry->addr
            && prior->len == entry->len) {
            queue->coalesced++;
            return LAB_WRITEBACK_OK;
        }
    }
    return lab_writeback_push(queue, entry);
}

LabWritebackResult lab_writeback_append(LabWritebackQueue *queue,
    const LabWriteback *entry) {
    if (!lab_writeback_valid(queue, entry)) return LAB_WRITEBACK_INVALID;
    return lab_writeback_push(queue, entry);
}
