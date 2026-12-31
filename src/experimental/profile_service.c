#include "profile_service.h"

#include <stddef.h>
#include <string.h>

static bool valid_utf8(const char *text, size_t max_bytes) {
    if (!text) return false;
    size_t length = strlen(text);
    if (length == 0 || length > max_bytes) return false;
    const unsigned char *bytes = (const unsigned char *)text;
    for (size_t index = 0; index < length;) {
        unsigned char first = bytes[index];
        uint32_t point;
        size_t count;
        if (first < 0x80) {
            point = first;
            count = 1;
        } else if ((first & 0xE0) == 0xC0) {
            point = first & 0x1F;
            count = 2;
        } else if ((first & 0xF0) == 0xE0) {
            point = first & 0x0F;
            count = 3;
        } else if ((first & 0xF8) == 0xF0) {
            point = first & 0x07;
            count = 4;
        } else {
            return false;
        }
        if (index + count > length) return false;
        for (size_t offset = 1; offset < count; offset++) {
            if ((bytes[index + offset] & 0xC0) != 0x80) return false;
            point = (point << 6) | (bytes[index + offset] & 0x3F);
        }
        if ((count == 2 && point < 0x80) || (count == 3 && point < 0x800)
            || (count == 4 && point < 0x10000)) return false;
        if (point > 0x10FFFF || (point >= 0xD800 && point <= 0xDFFF)) return false;
        if (point < 0x20 || (point >= 0x7F && point <= 0x9F)) return false;
        index += count;
    }
    return true;
}

static bool valid_chars(const char *value, size_t max_chars, bool allow_dot) {
    if (!value) return false;
    size_t length = strlen(value);
    if (length == 0 || length > max_chars) return false;
    for (size_t index = 0; index < length; index++) {
        char c = value[index];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '_' || (allow_dot && c == '.')) continue;
        return false;
    }
    return true;
}

static bool valid_language(const char *value) {
    if (!value) return false;
    size_t length = strlen(value);
    if (length < 2 || length > LAB_LANGUAGE_CHARS) return false;
    if (value[0] < 'a' || value[0] > 'z') return false;
    for (size_t index = 1; index < length; index++) {
        char c = value[index];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9') || c == '-') continue;
        return false;
    }
    return true;
}

void lab_profile_store_init(LabProfileStore *store) {
    if (!store) return;
    memset(store, 0, sizeof(*store));
}

LabServiceResult lab_profile_create(LabProfileStore *store, const char *id,
    const char *name, const char *language) {
    if (!store || !valid_chars(id, LAB_PROFILE_ID_CHARS, false)
        || !valid_utf8(name, LAB_PROFILE_NAME_BYTES) || !valid_language(language))
        return LAB_SERVICE_INVALID;
    for (uint32_t index = 0; index < store->count; index++) {
        if (strcmp(store->profiles[index].id, id) == 0)
            return LAB_SERVICE_EXISTS;
    }
    if (store->count >= LAB_PROFILE_SLOTS) return LAB_SERVICE_FULL;
    LabProfile *profile = &store->profiles[store->count++];
    memset(profile, 0, sizeof(*profile));
    profile->used = true;
    memcpy(profile->id, id, strlen(id) + 1);
    memcpy(profile->name, name, strlen(name) + 1);
    memcpy(profile->language, language, strlen(language) + 1);
    profile->generation = 1;
    return LAB_SERVICE_OK;
}

LabServiceResult lab_profile_select(const LabProfileStore *store,
    const char *id, const LabProfile **out) {
    if (out) *out = NULL;
    if (!store || !out || !valid_chars(id, LAB_PROFILE_ID_CHARS, false))
        return LAB_SERVICE_INVALID;
    for (uint32_t index = 0; index < store->count; index++) {
        if (strcmp(store->profiles[index].id, id) == 0) {
            *out = &store->profiles[index];
            return LAB_SERVICE_OK;
        }
    }
    return LAB_SERVICE_NOT_FOUND;
}

LabServiceResult lab_profile_begin_update(LabProfileStore *store,
    const char *id, const char *name, const char *language) {
    if (!store || !valid_chars(id, LAB_PROFILE_ID_CHARS, false)
        || !valid_utf8(name, LAB_PROFILE_NAME_BYTES) || !valid_language(language))
        return LAB_SERVICE_INVALID;
    for (uint32_t index = 0; index < store->count; index++) {
        if (strcmp(store->profiles[index].id, id) != 0) continue;
        if (store->pending) return LAB_SERVICE_BUSY;
        store->pending = true;
        store->pending_slot = index;
        memcpy(store->pending_name, name, strlen(name) + 1);
        memcpy(store->pending_language, language, strlen(language) + 1);
        return LAB_SERVICE_OK;
    }
    return LAB_SERVICE_NOT_FOUND;
}

LabServiceResult lab_profile_commit_update(LabProfileStore *store) {
    if (!store || !store->pending) return LAB_SERVICE_INVALID;
    LabProfile *profile = &store->profiles[store->pending_slot];
    if (!profile->used) {
        store->pending = false;
        return LAB_SERVICE_NOT_FOUND;
    }
    memcpy(profile->name, store->pending_name, sizeof(profile->name));
    memcpy(profile->language, store->pending_language, sizeof(profile->language));
    profile->generation++;
    store->pending = false;
    return LAB_SERVICE_OK;
}

LabServiceResult lab_profile_cancel_update(LabProfileStore *store) {
    if (!store || !store->pending) return LAB_SERVICE_INVALID;
    store->pending = false;
    return LAB_SERVICE_OK;
}

void lab_text_catalog_init(LabTextCatalog *catalog) {
    if (!catalog) return;
    memset(catalog, 0, sizeof(*catalog));
}

LabServiceResult lab_text_add(LabTextCatalog *catalog, const char *key,
    const char *language, const char *text) {
    if (!catalog || !valid_chars(key, LAB_TEXT_KEY_CHARS, true)
        || !valid_language(language) || !valid_utf8(text, LAB_TEXT_BYTES))
        return LAB_SERVICE_INVALID;
    for (uint32_t index = 0; index < catalog->count; index++) {
        if (strcmp(catalog->entries[index].key, key) == 0
            && strcmp(catalog->entries[index].language, language) == 0)
            return LAB_SERVICE_EXISTS;
    }
    if (catalog->count >= LAB_TEXT_ENTRIES) return LAB_SERVICE_FULL;
    LabTextEntry *entry = &catalog->entries[catalog->count++];
    memset(entry, 0, sizeof(*entry));
    entry->used = true;
    memcpy(entry->key, key, strlen(key) + 1);
    memcpy(entry->language, language, strlen(language) + 1);
    memcpy(entry->text, text, strlen(text) + 1);
    return LAB_SERVICE_OK;
}

LabServiceResult lab_text_lookup(const LabTextCatalog *catalog,
    const char *key, const char *requested, const char *fallback,
    const char **out, bool *used_fallback) {
    if (out) *out = NULL;
    if (used_fallback) *used_fallback = false;
    if (!catalog || !out || !valid_chars(key, LAB_TEXT_KEY_CHARS, true)
        || !valid_language(requested) || !valid_language(fallback))
        return LAB_SERVICE_INVALID;
    for (uint32_t index = 0; index < catalog->count; index++) {
        if (strcmp(catalog->entries[index].key, key) == 0
            && strcmp(catalog->entries[index].language, requested) == 0) {
            *out = catalog->entries[index].text;
            return LAB_SERVICE_OK;
        }
    }
    for (uint32_t index = 0; index < catalog->count; index++) {
        if (strcmp(catalog->entries[index].key, key) == 0
            && strcmp(catalog->entries[index].language, fallback) == 0) {
            *out = catalog->entries[index].text;
            if (used_fallback) *used_fallback = true;
            return LAB_SERVICE_OK;
        }
    }
    return LAB_SERVICE_NOT_FOUND;
}
