#include "pipeline_cache_store.h"

#include <stddef.h>
#include <string.h>

static void clear_transaction(LabPipelineCacheStore *store) {
    store->open = false;
    store->failed = false;
    store->flushed = false;
    store->synced = false;
    store->staged_bytes = 0;
    store->written = 0;
}

void lab_cache_store_init(LabPipelineCacheStore *store) {
    if (!store) return;
    memset(store, 0, sizeof(*store));
}

LabCacheStoreResult lab_cache_store_begin(LabPipelineCacheStore *store,
    const uint8_t *artifact, size_t bytes) {
    if (!store || !artifact || bytes == 0 || bytes > LAB_CACHE_STORE_MAX
        || store->open || store->failed || store->staged_bytes != 0)
        return LAB_CACHE_STORE_INVALID;
    clear_transaction(store);
    memcpy(store->staged, artifact, bytes);
    store->staged_bytes = bytes;
    store->open = true;
    return LAB_CACHE_STORE_OK;
}

LabCacheStoreResult lab_cache_store_write(LabPipelineCacheStore *store, size_t bytes) {
    if (!store || !store->open || store->failed || bytes == 0
        || bytes > store->staged_bytes - store->written)
        return LAB_CACHE_STORE_INVALID;
    store->written += bytes;
    return LAB_CACHE_STORE_OK;
}

LabCacheStoreResult lab_cache_store_flush(LabPipelineCacheStore *store, bool ok) {
    if (!store || !store->open || store->failed) return LAB_CACHE_STORE_INVALID;
    if (!ok) {
        store->failed = true;
        return LAB_CACHE_STORE_IO;
    }
    store->flushed = true;
    return LAB_CACHE_STORE_OK;
}

LabCacheStoreResult lab_cache_store_sync(LabPipelineCacheStore *store, bool ok) {
    if (!store || !store->open || store->failed || !store->flushed)
        return LAB_CACHE_STORE_INVALID;
    if (!ok) {
        store->failed = true;
        return LAB_CACHE_STORE_IO;
    }
    store->synced = true;
    return LAB_CACHE_STORE_OK;
}

LabCacheStoreResult lab_cache_store_close(LabPipelineCacheStore *store, bool ok) {
    if (!store || !store->open || store->failed) return LAB_CACHE_STORE_INVALID;
    if (!ok) {
        store->failed = true;
        return LAB_CACHE_STORE_IO;
    }
    store->open = false;
    return LAB_CACHE_STORE_OK;
}

LabCacheStoreResult lab_cache_store_rename(LabPipelineCacheStore *store, bool ok) {
    if (!store || store->open || store->failed || !store->flushed || !store->synced
        || store->written != store->staged_bytes)
        return LAB_CACHE_STORE_INVALID;
    if (!ok) return LAB_CACHE_STORE_IO;
    memcpy(store->published, store->staged, store->staged_bytes);
    store->published_bytes = store->staged_bytes;
    store->has_published = true;
    clear_transaction(store);
    return LAB_CACHE_STORE_OK;
}

LabCacheStoreResult lab_cache_store_abort(LabPipelineCacheStore *store) {
    if (!store || (!store->open && !store->failed && store->staged_bytes == 0))
        return LAB_CACHE_STORE_INVALID;
    clear_transaction(store);
    return LAB_CACHE_STORE_OK;
}

LabCacheStoreResult lab_cache_store_published(const LabPipelineCacheStore *store,
    const uint8_t **artifact, size_t *bytes) {
    if (artifact) *artifact = NULL;
    if (bytes) *bytes = 0;
    if (!store || !artifact || !bytes) return LAB_CACHE_STORE_INVALID;
    if (!store->has_published) return LAB_CACHE_STORE_NOT_FOUND;
    *artifact = store->published;
    *bytes = store->published_bytes;
    return LAB_CACHE_STORE_OK;
}
