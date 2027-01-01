#include "profile_lock.h"

#include <string.h>

void lab_profile_locks_init(LabProfileLocks *locks) {
    if (!locks) return;
    memset(locks, 0, sizeof(*locks));
}

static bool copy_text(char *out, unsigned out_size, const char *text, size_t bytes) {
    if (!out || out_size == 0 || bytes >= out_size) return false;
    memcpy(out, text, bytes);
    out[bytes] = '\0';
    return true;
}

// Collapse separators, dot segments and dot-dot segments in a bounded path.
static LabProfileLockResult normalize_lexical(const char *path,
    char *out, unsigned out_size) {
    if (!path || !out || out_size < 2) return LAB_PROFILE_LOCK_INVALID;
    size_t length = strlen(path);
    if (length == 0 || length > LAB_PROFILE_LOCK_PATH) return LAB_PROFILE_LOCK_INVALID;

    const char *segments[16];
    size_t segment_lengths[16];
    unsigned count = 0;
    bool absolute = path[0] == '/';
    size_t index = 0;
    while (index < length) {
        while (index < length && path[index] == '/') index++;
        if (index == length) break;
        size_t start = index;
        while (index < length && path[index] != '/') index++;
        size_t bytes = index - start;
        if (bytes == 1 && path[start] == '.') continue;
        if (bytes == 2 && path[start] == '.' && path[start + 1] == '.') {
            if (count == 0) {
                if (absolute) continue;
                return LAB_PROFILE_LOCK_INVALID;
            }
            count--;
            continue;
        }
        if (count == 16) return LAB_PROFILE_LOCK_INVALID;
        segments[count] = path + start;
        segment_lengths[count] = bytes;
        count++;
    }

    size_t used = 0;
    if (absolute) out[used++] = '/';
    for (unsigned segment = 0; segment < count; segment++) {
        if (segment > 0) {
            if (used + 1 >= out_size) return LAB_PROFILE_LOCK_INVALID;
            out[used++] = '/';
        }
        if (used + segment_lengths[segment] >= out_size)
            return LAB_PROFILE_LOCK_INVALID;
        memcpy(out + used, segments[segment], segment_lengths[segment]);
        used += segment_lengths[segment];
    }
    if (used == 0) out[used++] = '.';
    out[used] = '\0';
    return LAB_PROFILE_LOCK_OK;
}

LabProfileLockResult lab_profile_lock_canonical(const LabProfileLocks *locks,
    const char *path, char *out, unsigned out_size) {
    if (!locks || !path || !out || out_size < 2)
        return LAB_PROFILE_LOCK_INVALID;
    char normalized[LAB_PROFILE_LOCK_PATH + 1];
    if (normalize_lexical(path, normalized, sizeof(normalized))
        != LAB_PROFILE_LOCK_OK)
        return LAB_PROFILE_LOCK_INVALID;
    for (uint32_t index = 0; index < locks->alias_count; index++) {
        if (!strcmp(normalized, locks->aliases[index].alias)) {
            if (!copy_text(out, out_size, locks->aliases[index].target,
                strlen(locks->aliases[index].target)))
                return LAB_PROFILE_LOCK_INVALID;
            return LAB_PROFILE_LOCK_OK;
        }
    }
    if (!copy_text(out, out_size, normalized, strlen(normalized)))
        return LAB_PROFILE_LOCK_INVALID;
    return LAB_PROFILE_LOCK_OK;
}

static int find_profile(const LabProfileLocks *locks, const char *path,
    LabProfileLockSlot **slot_out) {
    if (!locks || !path || !slot_out) return -1;
    char canonical[LAB_PROFILE_LOCK_PATH + 1];
    if (lab_profile_lock_canonical(locks, path, canonical, sizeof(canonical))
        != LAB_PROFILE_LOCK_OK)
        return -1;
    for (uint32_t index = 0; index < locks->slot_count; index++) {
        if (locks->slots[index].used
            && !strcmp(locks->slots[index].path, canonical)) {
            *slot_out = (LabProfileLockSlot *)&locks->slots[index];
            return 0;
        }
    }
    return -1;
}

LabProfileLockResult lab_profile_lock_add_profile(LabProfileLocks *locks,
    const char *path, bool unavailable) {
    if (!locks || !path) return LAB_PROFILE_LOCK_INVALID;
    char canonical[LAB_PROFILE_LOCK_PATH + 1];
    if (normalize_lexical(path, canonical, sizeof(canonical))
        != LAB_PROFILE_LOCK_OK)
        return LAB_PROFILE_LOCK_INVALID;
    for (uint32_t index = 0; index < locks->slot_count; index++) {
        if (locks->slots[index].used && !strcmp(locks->slots[index].path, canonical))
            return LAB_PROFILE_LOCK_EXISTS;
    }
    if (locks->slot_count == LAB_PROFILE_LOCK_SLOTS)
        return LAB_PROFILE_LOCK_FULL;
    LabProfileLockSlot *slot = &locks->slots[locks->slot_count++];
    memset(slot, 0, sizeof(*slot));
    slot->used = true;
    slot->unavailable = unavailable;
    copy_text(slot->path, sizeof(slot->path), canonical, strlen(canonical));
    return LAB_PROFILE_LOCK_OK;
}

LabProfileLockResult lab_profile_lock_add_alias(LabProfileLocks *locks,
    const char *alias, const char *target) {
    if (!locks || !alias || !target) return LAB_PROFILE_LOCK_INVALID;
    if (locks->alias_count == LAB_PROFILE_LOCK_ALIASES)
        return LAB_PROFILE_LOCK_FULL;
    char canonical_alias[LAB_PROFILE_LOCK_PATH + 1];
    char canonical_target[LAB_PROFILE_LOCK_PATH + 1];
    if (normalize_lexical(alias, canonical_alias, sizeof(canonical_alias))
        != LAB_PROFILE_LOCK_OK
        || normalize_lexical(target, canonical_target, sizeof(canonical_target))
        != LAB_PROFILE_LOCK_OK)
        return LAB_PROFILE_LOCK_INVALID;
    for (uint32_t index = 0; index < locks->alias_count; index++) {
        if (!strcmp(locks->aliases[index].alias, canonical_alias))
            return LAB_PROFILE_LOCK_EXISTS;
    }
    LabProfileLockAlias *entry = &locks->aliases[locks->alias_count++];
    memset(entry, 0, sizeof(*entry));
    copy_text(entry->alias, sizeof(entry->alias), canonical_alias,
        strlen(canonical_alias));
    copy_text(entry->target, sizeof(entry->target), canonical_target,
        strlen(canonical_target));
    return LAB_PROFILE_LOCK_OK;
}

LabProfileLockResult lab_profile_lock_acquire(LabProfileLocks *locks,
    const char *path, uint32_t owner) {
    if (!locks || !path || owner == 0) return LAB_PROFILE_LOCK_INVALID;
    LabProfileLockSlot *slot = NULL;
    if (find_profile(locks, path, &slot) != 0) return LAB_PROFILE_LOCK_NOT_FOUND;
    if (slot->unavailable) return LAB_PROFILE_LOCK_UNLOCKED;
    if (slot->held) return LAB_PROFILE_LOCK_BUSY;
    slot->held = true;
    slot->owner = owner;
    return LAB_PROFILE_LOCK_OK;
}

LabProfileLockResult lab_profile_lock_release(LabProfileLocks *locks,
    const char *path, uint32_t owner) {
    if (!locks || !path || owner == 0) return LAB_PROFILE_LOCK_INVALID;
    LabProfileLockSlot *slot = NULL;
    if (find_profile(locks, path, &slot) != 0) return LAB_PROFILE_LOCK_NOT_FOUND;
    if (!slot->held || slot->owner != owner) return LAB_PROFILE_LOCK_NOT_HELD;
    slot->held = false;
    slot->owner = 0;
    return LAB_PROFILE_LOCK_OK;
}

uint32_t lab_profile_lock_force_exit(LabProfileLocks *locks, uint32_t owner) {
    if (!locks || owner == 0) return 0;
    uint32_t released = 0;
    for (uint32_t index = 0; index < locks->slot_count; index++) {
        LabProfileLockSlot *slot = &locks->slots[index];
        if (slot->used && slot->held && slot->owner == owner) {
            slot->held = false;
            slot->owner = 0;
            released++;
        }
    }
    return released;
}

bool lab_profile_lock_is_held(const LabProfileLocks *locks, const char *path) {
    LabProfileLockSlot *slot = NULL;
    if (find_profile(locks, path, &slot) != 0) return false;
    return slot->held;
}
