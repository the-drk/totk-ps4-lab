#ifndef LAB_PROFILE_SERVICE_H
#define LAB_PROFILE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for the M8 user profile and UI text service boundary. It
// validates synthetic UTF-8 text, bounded profile updates and locale fallback.
// It is not a console profile store, a save path or a runtime UI service.
enum {
    LAB_PROFILE_SLOTS = 4,
    LAB_PROFILE_ID_CHARS = 15,
    LAB_PROFILE_NAME_BYTES = 31,
    LAB_LANGUAGE_CHARS = 7,
    LAB_TEXT_ENTRIES = 8,
    LAB_TEXT_KEY_CHARS = 15,
    LAB_TEXT_BYTES = 47,
};

typedef enum {
    LAB_SERVICE_OK,
    LAB_SERVICE_INVALID,
    LAB_SERVICE_EXISTS,
    LAB_SERVICE_FULL,
    LAB_SERVICE_NOT_FOUND,
    LAB_SERVICE_BUSY,
} LabServiceResult;

typedef struct {
    bool used;
    char id[LAB_PROFILE_ID_CHARS + 1];
    char name[LAB_PROFILE_NAME_BYTES + 1];
    char language[LAB_LANGUAGE_CHARS + 1];
    uint64_t generation;
} LabProfile;

typedef struct {
    LabProfile profiles[LAB_PROFILE_SLOTS];
    uint32_t count;
    bool pending;
    uint32_t pending_slot;
    char pending_name[LAB_PROFILE_NAME_BYTES + 1];
    char pending_language[LAB_LANGUAGE_CHARS + 1];
} LabProfileStore;

void lab_profile_store_init(LabProfileStore *store);

// Create a profile with generation 1. Duplicate ids fail and fill order is stable.
LabServiceResult lab_profile_create(LabProfileStore *store, const char *id,
    const char *name, const char *language);

// Find a profile by id. A missing id returns NOT_FOUND and clears the output.
LabServiceResult lab_profile_select(const LabProfileStore *store,
    const char *id, const LabProfile **out);

// Stage, commit or cancel a profile name and language update. Only one update
// may be pending. Commit increments the generation; cancel leaves it unchanged.
LabServiceResult lab_profile_begin_update(LabProfileStore *store,
    const char *id, const char *name, const char *language);
LabServiceResult lab_profile_commit_update(LabProfileStore *store);
LabServiceResult lab_profile_cancel_update(LabProfileStore *store);

typedef struct {
    bool used;
    char key[LAB_TEXT_KEY_CHARS + 1];
    char language[LAB_LANGUAGE_CHARS + 1];
    char text[LAB_TEXT_BYTES + 1];
} LabTextEntry;

typedef struct {
    LabTextEntry entries[LAB_TEXT_ENTRIES];
    uint32_t count;
} LabTextCatalog;

void lab_text_catalog_init(LabTextCatalog *catalog);

// Add one localized string. Keys and languages are bounded ASCII identifiers
// and text must be valid non-control UTF-8 within LAB_TEXT_BYTES.
LabServiceResult lab_text_add(LabTextCatalog *catalog, const char *key,
    const char *language, const char *text);

// Look up a key in the requested language, then the fallback language. The
// optional fallback flag reports when the requested language missed.
LabServiceResult lab_text_lookup(const LabTextCatalog *catalog,
    const char *key, const char *requested, const char *fallback,
    const char **out, bool *used_fallback);

#endif
