#ifndef LAB_PROFILE_LOCK_H
#define LAB_PROFILE_LOCK_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for shared-profile startup exclusion based on the upstream MIT
// profile lock check pattern. Lexical dot segments and registered directory
// aliases resolve to one profile, an owner holds at most one lock per profile,
// and forced owner exit releases its locks. An unavailable lock file path
// permits startup without a lock while keeping the path unchanged.
// This is not an OS file lock, a filesystem adapter or a console profile path.
enum {
    LAB_PROFILE_LOCK_SLOTS = 8,
    LAB_PROFILE_LOCK_ALIASES = 4,
    LAB_PROFILE_LOCK_PATH = 63,
};

typedef enum {
    LAB_PROFILE_LOCK_OK,
    LAB_PROFILE_LOCK_INVALID,
    LAB_PROFILE_LOCK_EXISTS,
    LAB_PROFILE_LOCK_FULL,
    LAB_PROFILE_LOCK_NOT_FOUND,
    LAB_PROFILE_LOCK_BUSY,
    LAB_PROFILE_LOCK_UNLOCKED,
    LAB_PROFILE_LOCK_NOT_HELD,
} LabProfileLockResult;

typedef struct {
    bool used;
    bool unavailable;
    bool held;
    uint32_t owner;
    char path[LAB_PROFILE_LOCK_PATH + 1];
} LabProfileLockSlot;

typedef struct {
    char alias[LAB_PROFILE_LOCK_PATH + 1];
    char target[LAB_PROFILE_LOCK_PATH + 1];
} LabProfileLockAlias;

typedef struct {
    LabProfileLockSlot slots[LAB_PROFILE_LOCK_SLOTS];
    uint32_t slot_count;
    LabProfileLockAlias aliases[LAB_PROFILE_LOCK_ALIASES];
    uint32_t alias_count;
} LabProfileLocks;

void lab_profile_locks_init(LabProfileLocks *locks);

// Add a profile directory. The canonical path must be nonempty, bounded and
// unique. An unavailable lock marks a lock path that is a directory.
LabProfileLockResult lab_profile_lock_add_profile(LabProfileLocks *locks,
    const char *path, bool unavailable);

// Register a directory alias, such as a symlink, that resolves to an existing
// canonical profile path. Alias and target are normalized before matching.
LabProfileLockResult lab_profile_lock_add_alias(LabProfileLocks *locks,
    const char *alias, const char *target);

// Normalize one path: collapse repeated separators and dot segments, resolve
// dot-dot segments, then substitute a registered alias.
LabProfileLockResult lab_profile_lock_canonical(const LabProfileLocks *locks,
    const char *path, char *out, unsigned out_size);

// Acquire startup ownership for an owner id. An unavailable lock path returns
// UNLOCKED and permits startup. A held profile returns BUSY.
LabProfileLockResult lab_profile_lock_acquire(LabProfileLocks *locks,
    const char *path, uint32_t owner);

// Release a lock held by this owner.
LabProfileLockResult lab_profile_lock_release(LabProfileLocks *locks,
    const char *path, uint32_t owner);

// Release every lock held by an owner, as process termination does.
uint32_t lab_profile_lock_force_exit(LabProfileLocks *locks, uint32_t owner);

// Report whether the canonical profile is currently held.
bool lab_profile_lock_is_held(const LabProfileLocks *locks, const char *path);

#endif
