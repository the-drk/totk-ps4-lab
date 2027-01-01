#include "profile_lock.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "profile lock contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabProfileLocks locks;
    char canonical[LAB_PROFILE_LOCK_PATH + 1];
    unsigned rejected = 0;

    lab_profile_locks_init(&locks);
    CHECK(lab_profile_lock_add_profile(&locks, "/tmp/profile", false)
        == LAB_PROFILE_LOCK_OK);
    CHECK(lab_profile_lock_add_profile(&locks, "/tmp/other", false)
        == LAB_PROFILE_LOCK_OK);
    CHECK(lab_profile_lock_add_profile(&locks, "/tmp/unavailable", true)
        == LAB_PROFILE_LOCK_OK);
    CHECK(lab_profile_lock_add_profile(&locks, "/tmp/./profile", false)
        == LAB_PROFILE_LOCK_EXISTS);
    rejected++;
    CHECK(lab_profile_lock_add_profile(&locks, NULL, false)
        == LAB_PROFILE_LOCK_INVALID);
    CHECK(lab_profile_lock_add_profile(&locks, "", false)
        == LAB_PROFILE_LOCK_INVALID);
    CHECK(lab_profile_lock_add_profile(&locks, "../escape", false)
        == LAB_PROFILE_LOCK_INVALID);
    rejected += 3;
    CHECK(lab_profile_lock_add_alias(&locks, "/tmp/alias-profile", "/tmp/profile")
        == LAB_PROFILE_LOCK_OK);
    CHECK(lab_profile_lock_add_alias(&locks, "/tmp/alias-profile", "/tmp/other")
        == LAB_PROFILE_LOCK_EXISTS);
    CHECK(lab_profile_lock_add_alias(&locks, NULL, "/tmp/profile")
        == LAB_PROFILE_LOCK_INVALID);
    rejected += 2;
    puts("PASS profile lock setup and alias validation");

    CHECK(lab_profile_lock_canonical(&locks, "/tmp/x/../profile", canonical,
        sizeof(canonical)) == LAB_PROFILE_LOCK_OK
        && !strcmp(canonical, "/tmp/profile"));
    CHECK(lab_profile_lock_canonical(&locks, "/tmp//profile/./", canonical,
        sizeof(canonical)) == LAB_PROFILE_LOCK_OK
        && !strcmp(canonical, "/tmp/profile"));
    CHECK(lab_profile_lock_canonical(&locks, "/tmp/alias-profile", canonical,
        sizeof(canonical)) == LAB_PROFILE_LOCK_OK
        && !strcmp(canonical, "/tmp/profile"));
    CHECK(lab_profile_lock_canonical(&locks, "/tmp/other", canonical,
        sizeof(canonical)) == LAB_PROFILE_LOCK_OK
        && !strcmp(canonical, "/tmp/other"));
    puts("PASS profile lock path canonicalization and alias resolution");

    // Owner 1 starts on the profile.
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/profile", 1)
        == LAB_PROFILE_LOCK_OK);
    CHECK(lab_profile_lock_is_held(&locks, "/tmp/profile"));
    // A second startup must fail through the same path, a dot-dot alias and a
    // registered directory alias.
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/profile", 2)
        == LAB_PROFILE_LOCK_BUSY);
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/tmp/../profile", 2)
        == LAB_PROFILE_LOCK_BUSY);
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/alias-profile", 2)
        == LAB_PROFILE_LOCK_BUSY);
    CHECK(lab_profile_lock_release(&locks, "/tmp/profile", 2)
        == LAB_PROFILE_LOCK_NOT_HELD);
    rejected++;
    // Copying the lock file does not carry ownership: another profile and its
    // own lock state stay independent.
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/other", 2)
        == LAB_PROFILE_LOCK_OK);
    puts("PASS profile lock excludes aliases and keeps separate profiles independent");

    // Forced exit of the owner releases only its profile, as process
    // termination does. A fresh owner can then start.
    CHECK(lab_profile_lock_force_exit(&locks, 1) == 1);
    CHECK(!lab_profile_lock_is_held(&locks, "/tmp/profile"));
    CHECK(lab_profile_lock_is_held(&locks, "/tmp/other"));
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/alias-profile", 3)
        == LAB_PROFILE_LOCK_OK);
    CHECK(lab_profile_lock_release(&locks, "/tmp/profile", 3)
        == LAB_PROFILE_LOCK_OK);
    CHECK(lab_profile_lock_release(&locks, "/tmp/profile", 3)
        == LAB_PROFILE_LOCK_NOT_HELD);
    rejected++;
    CHECK(lab_profile_lock_release(&locks, "/tmp/other", 2)
        == LAB_PROFILE_LOCK_OK);
    puts("PASS profile lock forced exit and release");

    // An unavailable lock path permits startup without counting as held, and
    // repeated startups still succeed without changing the path state.
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/unavailable", 1)
        == LAB_PROFILE_LOCK_UNLOCKED);
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/unavailable", 2)
        == LAB_PROFILE_LOCK_UNLOCKED);
    CHECK(!lab_profile_lock_is_held(&locks, "/tmp/unavailable"));
    CHECK(lab_profile_lock_release(&locks, "/tmp/unavailable", 1)
        == LAB_PROFILE_LOCK_NOT_HELD);
    CHECK(locks.slots[2].unavailable && locks.slots[2].used);
    rejected++;
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/missing", 1)
        == LAB_PROFILE_LOCK_NOT_FOUND);
    CHECK(lab_profile_lock_acquire(NULL, "/tmp/profile", 1)
        == LAB_PROFILE_LOCK_INVALID);
    CHECK(lab_profile_lock_acquire(&locks, "/tmp/profile", 0)
        == LAB_PROFILE_LOCK_INVALID);
    rejected += 3;
    puts("PASS profile lock unavailable lock path permits startup");

    // Fill the profile table to check the bounded limit.
    for (unsigned index = 0; index < 5; index++) {
        char path[32];
        snprintf(path, sizeof(path), "/tmp/extra-%u", index);
        CHECK(lab_profile_lock_add_profile(&locks, path, false)
            == LAB_PROFILE_LOCK_OK);
    }
    CHECK(lab_profile_lock_add_profile(&locks, "/tmp/overflow", false)
        == LAB_PROFILE_LOCK_FULL);
    puts("PASS profile lock bounded profile table");

    printf("PASS profile lock contract: profiles=%u aliases=%u busy=%u "
        "unavailable=1 forced=1 rejected=%u\n",
        locks.slot_count, locks.alias_count, 3u, rejected);
    return 0;
}
