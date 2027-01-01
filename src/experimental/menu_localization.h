#ifndef LAB_MENU_LOCALIZATION_H
#define LAB_MENU_LOCALIZATION_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for M8 menu localization keyed by English UI text, based on the
// menu_lang pattern from the Mario Kart 8 Deluxe PS4 reference (MIT). It uses
// original synthetic text, not game strings. It is not a console UI service,
// a settings store or a font renderer.
enum {
    LAB_MENU_ENTRIES = 12,
    LAB_MENU_TEXT_BYTES = 63,
};

typedef enum {
    LAB_MENU_OK,
    LAB_MENU_INVALID,
    LAB_MENU_DUPLICATE,
    LAB_MENU_FULL,
} LabMenuResult;

typedef struct {
    char en[LAB_MENU_TEXT_BYTES + 1];
    char pt[LAB_MENU_TEXT_BYTES + 1];
    char es[LAB_MENU_TEXT_BYTES + 1];
} LabMenuEntry;

typedef struct {
    LabMenuEntry entries[LAB_MENU_ENTRIES];
    unsigned count;
    int configured; // -1 is auto, 0 is English, 1 is Portuguese, 2 is Spanish.
    int system_language;
    uint64_t generation;
    uint64_t seen_generation;
    bool resolved_valid;
    int resolved;
    unsigned refreshes;
    unsigned lookups;
    unsigned fallbacks;
} LabMenuLocalization;

void lab_menu_loc_init(LabMenuLocalization *state);

// Add one row keyed by its English text. All three texts must be non-empty,
// valid non-control UTF-8 within LAB_MENU_TEXT_BYTES and carry the same printf
// format specifier sequence. Duplicate English keys are rejected.
LabMenuResult lab_menu_loc_add(LabMenuLocalization *state, const char *en,
    const char *pt, const char *es);

// Select "auto", "en", "pt" or "es". A valid change bumps the generation,
// which invalidates the cached resolved language.
LabMenuResult lab_menu_loc_set_language(LabMenuLocalization *state,
    const char *value);

// Set the console language. "pt" and "es" select those languages; any other
// valid lowercase ASCII language code falls back to English and counts as a
// fallback. A change bumps the generation.
LabMenuResult lab_menu_loc_set_system_language(LabMenuLocalization *state,
    const char *code);

// Resolve the active language. The result is cached until the generation
// changes, and refreshes counts cache recomputations.
LabMenuResult lab_menu_loc_resolve(LabMenuLocalization *state,
    int *language);

// Translate one English key. Unknown keys and English keep the input text.
// The returned pointer is valid while the state and input string live.
LabMenuResult lab_menu_loc_translate(LabMenuLocalization *state,
    const char *en, const char **out);

// A placeholder-free or format-carrying string can be checked on its own.
bool lab_menu_loc_format_agrees(const char *first, const char *second);

#endif
