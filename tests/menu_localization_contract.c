#include "menu_localization.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "menu localization contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static int translate_is(LabMenuLocalization *state, const char *en,
    const char *want) {
    const char *out = NULL;
    if (lab_menu_loc_translate(state, en, &out) != LAB_MENU_OK) return 0;
    return out && strcmp(out, want) == 0;
}

int main(void) {
    LabMenuLocalization state;
    int language = -1;
    unsigned rejected = 0;
    char long_text[LAB_MENU_TEXT_BYTES + 2];
    memset(long_text, 'A', sizeof(long_text) - 1);
    long_text[sizeof(long_text) - 1] = '\0';

    lab_menu_loc_init(&state);
    CHECK(state.count == 0 && state.configured == -1
        && state.system_language == 0 && state.generation == 0);
    CHECK(lab_menu_loc_resolve(NULL, &language) == LAB_MENU_INVALID);
    CHECK(lab_menu_loc_resolve(&state, NULL) == LAB_MENU_INVALID);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 0 && state.refreshes == 1);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && state.refreshes == 1);
    puts("PASS menu localization initial state and cached resolution");

    CHECK(lab_menu_loc_add(&state, "Start", "Iniciar", "Iniciar") == LAB_MENU_OK);
    CHECK(lab_menu_loc_add(&state, "Options", "Op\xC3\xA7\xC3\xB5" "es",
        "Opciones") == LAB_MENU_OK);
    CHECK(lab_menu_loc_add(&state, "Frame %d of %d", "Quadro %d de %d",
        "Fotograma %d de %d") == LAB_MENU_OK);
    CHECK(lab_menu_loc_add(&state, "Rate 100%%", "Taxa 100%%", "Tasa 100%%")
        == LAB_MENU_OK);
    CHECK(state.count == 4);
    CHECK(lab_menu_loc_add(&state, "Start", "Outro", "Otro")
        == LAB_MENU_DUPLICATE);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "", "Vazio", "Vacio") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "Empty pt", "", "Vacio") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "Empty es", "Vazio", "") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, long_text, "Longo", "Largo") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "\x01", "Um", "Uno") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "\xC0\xAF", "Dois", "Dos") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "\xED\xA0\x80", "Tres", "Tres")
        == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "Frame %d of %d", "Quadro %d de %s",
        "Fotograma %d de %d") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "Frame %d of %d", "Quadro %d de %d",
        "Fotograma %d de") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "Frame %q", "Quadro %q", "Fotograma %q")
        == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_add(&state, "Frame %", "Quadro %", "Fotograma %")
        == LAB_MENU_INVALID);
    rejected++;
    CHECK(!lab_menu_loc_format_agrees(NULL, "Text"));
    CHECK(!lab_menu_loc_format_agrees("Frame %d", "Frame %s"));
    CHECK(lab_menu_loc_format_agrees("Frame %02d of %d", "Fotograma %d de %2d"));
    puts("PASS menu localization row validation and format agreement");

    CHECK(translate_is(&state, "Start", "Start"));
    CHECK(translate_is(&state, "Missing key", "Missing key"));
    CHECK(state.lookups == 2 && state.refreshes == 1);
    CHECK(lab_menu_loc_set_language(&state, "pt") == LAB_MENU_OK);
    CHECK(state.generation == 1);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 1 && state.refreshes == 2);
    CHECK(translate_is(&state, "Options", "Op\xC3\xA7\xC3\xB5" "es"));
    CHECK(translate_is(&state, "Rate 100%%", "Taxa 100%%"));
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && state.refreshes == 2);
    uint64_t generation = state.generation;
    CHECK(lab_menu_loc_set_language(&state, "pt") == LAB_MENU_OK
        && state.generation == generation);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && state.refreshes == 2);
    puts("PASS menu localization explicit language and generation cache");

    CHECK(lab_menu_loc_set_language(&state, NULL) == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_set_language(&state, "fr") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_set_language(&state, "PT") == LAB_MENU_INVALID);
    rejected++;
    CHECK(state.generation == generation);
    CHECK(lab_menu_loc_translate(&state, NULL, &(const char *){0})
        == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_translate(&state, "Start", NULL) == LAB_MENU_INVALID);
    rejected++;
    puts("PASS menu localization rejects invalid inputs");

    CHECK(lab_menu_loc_set_language(&state, "auto") == LAB_MENU_OK);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 0 && state.refreshes == 3);
    CHECK(lab_menu_loc_set_system_language(&state, NULL) == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_set_system_language(&state, "pt!") == LAB_MENU_INVALID);
    rejected++;
    CHECK(lab_menu_loc_set_system_language(&state, "es") == LAB_MENU_OK);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 2 && state.refreshes == 4);
    CHECK(translate_is(&state, "Start", "Iniciar"));
    CHECK(translate_is(&state, "Frame %d of %d", "Fotograma %d de %d"));
    CHECK(lab_menu_loc_set_system_language(&state, "ja") == LAB_MENU_OK);
    CHECK(state.fallbacks == 1);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 0 && state.refreshes == 5);
    CHECK(translate_is(&state, "Options", "Options"));
    CHECK(lab_menu_loc_set_system_language(&state, "pt") == LAB_MENU_OK);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 1 && state.refreshes == 6);
    CHECK(translate_is(&state, "Start", "Iniciar"));
    puts("PASS menu localization auto language and unsupported fallback");

    CHECK(lab_menu_loc_set_language(&state, "en") == LAB_MENU_OK);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 0 && state.refreshes == 7);
    CHECK(lab_menu_loc_set_system_language(&state, "es") == LAB_MENU_OK);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 0 && state.refreshes == 8);
    CHECK(translate_is(&state, "Options", "Options"));
    CHECK(lab_menu_loc_set_language(&state, "auto") == LAB_MENU_OK);
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && language == 2 && state.refreshes == 9);
    CHECK(translate_is(&state, "Options", "Opciones"));
    puts("PASS menu localization explicit language overrides system");

    for (unsigned index = state.count; index < LAB_MENU_ENTRIES; ++index) {
        char key[16];
        snprintf(key, sizeof(key), "Item %u", index);
        CHECK(lab_menu_loc_add(&state, key, "Item PT", "Item ES") == LAB_MENU_OK);
    }
    CHECK(state.count == LAB_MENU_ENTRIES);
    CHECK(lab_menu_loc_add(&state, "Overflow", "Cheio", "Lleno") == LAB_MENU_FULL);
    rejected++;
    CHECK(lab_menu_loc_resolve(&state, &language) == LAB_MENU_OK
        && state.refreshes == 9);
    printf("PASS menu localization contract: entries=%u lookups=%u refreshes=%u "
        "fallbacks=%u rejected=%u\n",
        state.count, state.lookups, state.refreshes, state.fallbacks, rejected);
    return 0;
}
