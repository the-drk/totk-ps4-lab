#include "profile_service.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "profile service contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabProfileStore store;
    const LabProfile *profile = NULL;
    LabTextCatalog catalog;
    const char *text = NULL;
    bool fallback = false;
    unsigned rejected = 0;

    lab_profile_store_init(&store);
    CHECK(lab_profile_create(&store, "player1", "Link", "en-US") == LAB_SERVICE_OK);
    CHECK(lab_profile_create(&store, "player2", "\xE3\x83\xAA\xE3\x83\xB3\xE3\x82\xAF", "ja-JP")
        == LAB_SERVICE_OK);
    CHECK(store.count == 2);
    CHECK(lab_profile_create(&store, "player1", "Dup", "en-US") == LAB_SERVICE_EXISTS);
    rejected++;
    CHECK(lab_profile_create(&store, "Player", "Bad", "en-US") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_profile_create(&store, "player3", "", "en-US") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_profile_create(&store, "player3", "\xC0\xAF", "en-US") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_profile_create(&store, "player3", "\x01", "en-US") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_profile_create(&store, "player3", "Bad", "e") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_profile_create(&store, "player3", "Bad", "en_US") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_profile_create(&store, "player3", "Zelda", "en-US") == LAB_SERVICE_OK);
    CHECK(lab_profile_create(&store, "player4", "Impa", "en-US") == LAB_SERVICE_OK);
    CHECK(lab_profile_create(&store, "player5", "Navi", "en-US") == LAB_SERVICE_FULL);
    puts("PASS profile creation and input validation");

    CHECK(lab_profile_select(&store, "player2", &profile) == LAB_SERVICE_OK);
    CHECK(profile && strcmp(profile->name, "\xE3\x83\xAA\xE3\x83\xB3\xE3\x82\xAF") == 0
        && strcmp(profile->language, "ja-JP") == 0 && profile->generation == 1);
    CHECK(lab_profile_select(&store, "missing", &profile) == LAB_SERVICE_NOT_FOUND
        && profile == NULL);
    CHECK(lab_profile_select(&store, "player2", NULL) == LAB_SERVICE_INVALID);
    puts("PASS profile selection");

    CHECK(lab_profile_begin_update(&store, "player2", "Princess", "en-US") == LAB_SERVICE_OK);
    CHECK(lab_profile_begin_update(&store, "player1", "Other", "en-US") == LAB_SERVICE_BUSY);
    CHECK(lab_profile_begin_update(&store, "missing", "Other", "en-US") == LAB_SERVICE_NOT_FOUND);
    CHECK(lab_profile_commit_update(&store) == LAB_SERVICE_OK);
    CHECK(lab_profile_select(&store, "player2", &profile) == LAB_SERVICE_OK);
    CHECK(strcmp(profile->name, "Princess") == 0 && strcmp(profile->language, "en-US") == 0
        && profile->generation == 2);
    CHECK(lab_profile_commit_update(&store) == LAB_SERVICE_INVALID);
    CHECK(lab_profile_begin_update(&store, "player2", "Zelda", "ja-JP") == LAB_SERVICE_OK);
    CHECK(lab_profile_cancel_update(&store) == LAB_SERVICE_OK);
    CHECK(lab_profile_cancel_update(&store) == LAB_SERVICE_INVALID);
    CHECK(lab_profile_select(&store, "player2", &profile) == LAB_SERVICE_OK);
    CHECK(strcmp(profile->name, "Princess") == 0 && profile->generation == 2);
    puts("PASS profile staged update, commit and cancel");

    lab_text_catalog_init(&catalog);
    CHECK(lab_text_add(&catalog, "menu.start", "en-US", "Start") == LAB_SERVICE_OK);
    CHECK(lab_text_add(&catalog, "menu.start", "ja-JP", "\xE3\x81\xAF\xE3\x81\x98\xE3\x82\x81")
        == LAB_SERVICE_OK);
    CHECK(lab_text_add(&catalog, "menu.options", "en-US", "Options") == LAB_SERVICE_OK);
    CHECK(lab_text_add(&catalog, "menu.start", "en-US", "Dup") == LAB_SERVICE_EXISTS);
    rejected++;
    CHECK(lab_text_add(&catalog, "Bad Key", "en-US", "Text") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_text_add(&catalog, "menu.bad", "en-US", "\xED\xA0\x80") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_text_add(&catalog, "menu.bad", "en-US", "\x7F") == LAB_SERVICE_INVALID);
    rejected++;
    CHECK(lab_text_lookup(&catalog, "menu.start", "ja-JP", "en-US", &text, &fallback)
        == LAB_SERVICE_OK);
    CHECK(text && strcmp(text, "\xE3\x81\xAF\xE3\x81\x98\xE3\x82\x81") == 0 && !fallback);
    CHECK(lab_text_lookup(&catalog, "menu.start", "de-DE", "en-US", &text, &fallback)
        == LAB_SERVICE_OK);
    CHECK(text && strcmp(text, "Start") == 0 && fallback);
    CHECK(lab_text_lookup(&catalog, "menu.missing", "en-US", "ja-JP", &text, &fallback)
        == LAB_SERVICE_NOT_FOUND);
    CHECK(text == NULL && !fallback);
    CHECK(lab_text_lookup(&catalog, "Bad Key", "en-US", "ja-JP", &text, &fallback)
        == LAB_SERVICE_INVALID);
    rejected++;
    for (unsigned index = 0; index < 5; index++) {
        char key[16];
        snprintf(key, sizeof(key), "item.%u", index);
        CHECK(lab_text_add(&catalog, key, "en-US", "Value") == LAB_SERVICE_OK);
    }
    CHECK(catalog.count == LAB_TEXT_ENTRIES);
    CHECK(lab_text_add(&catalog, "item.overflow", "en-US", "Value") == LAB_SERVICE_FULL);
    puts("PASS text catalog validation and locale fallback");

    printf("PASS profile service contract: profiles=%u texts=%u fallbacks=1 commits=1 "
        "cancels=1 rejected=%u\n", store.count, catalog.count, rejected);
    return 0;
}
