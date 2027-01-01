#include "menu_localization.h"

#include <string.h>

static bool language_code(const char *value, size_t limit) {
    size_t length = 0;
    if (!value) return false;
    for (; value[length] != '\0'; ++length) {
        if (length >= limit) return false;
        char c = value[length];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-'))
            return false;
    }
    return length > 0;
}

static bool valid_utf8(const char *text) {
    if (!text) return false;
    const unsigned char *s = (const unsigned char *)text;
    size_t length = strlen(text);
    if (length == 0 || length > LAB_MENU_TEXT_BYTES) return false;
    size_t i = 0;
    while (i < length) {
        unsigned char c = s[i];
        if (c < 0x20 || c == 0x7F) return false;
        if (c < 0x80) {
            ++i;
        } else if (c >= 0xC2 && c <= 0xDF) {
            if (i + 1 >= length || (s[i + 1] & 0xC0) != 0x80) return false;
            i += 2;
        } else if (c == 0xE0) {
            if (i + 2 >= length || s[i + 1] < 0xA0 || s[i + 1] > 0xBF
                || (s[i + 2] & 0xC0) != 0x80)
                return false;
            i += 3;
        } else if ((c >= 0xE1 && c <= 0xEC) || (c >= 0xEE && c <= 0xEF)) {
            if (i + 2 >= length || (s[i + 1] & 0xC0) != 0x80
                || (s[i + 2] & 0xC0) != 0x80)
                return false;
            i += 3;
        } else if (c == 0xED) {
            if (i + 2 >= length || s[i + 1] < 0x80 || s[i + 1] > 0x9F
                || (s[i + 2] & 0xC0) != 0x80)
                return false;
            i += 3;
        } else if (c == 0xF0) {
            if (i + 3 >= length || s[i + 1] < 0x90 || s[i + 1] > 0xBF
                || (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80)
                return false;
            i += 4;
        } else if (c >= 0xF1 && c <= 0xF3) {
            if (i + 3 >= length || (s[i + 1] & 0xC0) != 0x80
                || (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80)
                return false;
            i += 4;
        } else if (c == 0xF4) {
            if (i + 3 >= length || s[i + 1] < 0x80 || s[i + 1] > 0x8F
                || (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80)
                return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

static bool format_signature(const char *text, char *signature, size_t size) {
    size_t out = 0;
    for (size_t i = 0; text[i] != '\0'; ++i) {
        if (text[i] != '%') continue;
        ++i;
        if (text[i] == '%') continue;
        if (text[i] == '\0') return false;
        while (text[i] == '0' || text[i] == '.' || text[i] == '-'
            || text[i] == '+' || text[i] == ' ' || text[i] == '#'
            || (text[i] >= '0' && text[i] <= '9'))
            ++i;
        if (text[i] == '\0') return false;
        if (!strchr("diuoxXscf", text[i])) return false;
        if (out + 1 >= size) return false;
        signature[out++] = text[i];
    }
    signature[out] = '\0';
    return true;
}

bool lab_menu_loc_format_agrees(const char *first, const char *second) {
    if (!first || !second) return false;
    char a[16], b[16];
    if (!format_signature(first, a, sizeof(a))) return false;
    if (!format_signature(second, b, sizeof(b))) return false;
    return strcmp(a, b) == 0;
}

void lab_menu_loc_init(LabMenuLocalization *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
    state->configured = -1;
    state->system_language = 0;
}

static unsigned find_entry(const LabMenuLocalization *state, const char *en) {
    for (unsigned i = 0; i < state->count; ++i)
        if (strcmp(state->entries[i].en, en) == 0) return i;
    return state->count;
}

LabMenuResult lab_menu_loc_add(LabMenuLocalization *state, const char *en,
    const char *pt, const char *es) {
    if (!state || !valid_utf8(en) || !valid_utf8(pt) || !valid_utf8(es)
        || !lab_menu_loc_format_agrees(en, pt)
        || !lab_menu_loc_format_agrees(en, es))
        return LAB_MENU_INVALID;
    if (find_entry(state, en) < state->count) return LAB_MENU_DUPLICATE;
    if (state->count >= LAB_MENU_ENTRIES) return LAB_MENU_FULL;
    LabMenuEntry *entry = &state->entries[state->count++];
    memcpy(entry->en, en, strlen(en) + 1);
    memcpy(entry->pt, pt, strlen(pt) + 1);
    memcpy(entry->es, es, strlen(es) + 1);
    return LAB_MENU_OK;
}

LabMenuResult lab_menu_loc_set_language(LabMenuLocalization *state,
    const char *value) {
    if (!state || !value) return LAB_MENU_INVALID;
    int configured;
    if (strcmp(value, "auto") == 0) configured = -1;
    else if (strcmp(value, "en") == 0) configured = 0;
    else if (strcmp(value, "pt") == 0) configured = 1;
    else if (strcmp(value, "es") == 0) configured = 2;
    else return LAB_MENU_INVALID;
    if (configured != state->configured) {
        state->configured = configured;
        ++state->generation;
    }
    return LAB_MENU_OK;
}

LabMenuResult lab_menu_loc_set_system_language(LabMenuLocalization *state,
    const char *code) {
    if (!state || !language_code(code, 7)) return LAB_MENU_INVALID;
    int language;
    if (strcmp(code, "pt") == 0) language = 1;
    else if (strcmp(code, "es") == 0) language = 2;
    else {
        language = 0;
        ++state->fallbacks;
    }
    if (language != state->system_language) {
        state->system_language = language;
        ++state->generation;
    }
    return LAB_MENU_OK;
}

LabMenuResult lab_menu_loc_resolve(LabMenuLocalization *state,
    int *language) {
    if (!state || !language) return LAB_MENU_INVALID;
    if (!state->resolved_valid || state->seen_generation != state->generation) {
        state->resolved = state->configured >= 0 ? state->configured
            : state->system_language;
        state->seen_generation = state->generation;
        state->resolved_valid = true;
        ++state->refreshes;
    }
    *language = state->resolved;
    return LAB_MENU_OK;
}

LabMenuResult lab_menu_loc_translate(LabMenuLocalization *state,
    const char *en, const char **out) {
    if (!state || !en || !out || !valid_utf8(en)) return LAB_MENU_INVALID;
    int language = 0;
    if (lab_menu_loc_resolve(state, &language) != LAB_MENU_OK)
        return LAB_MENU_INVALID;
    *out = en;
    ++state->lookups;
    if (language <= 0) return LAB_MENU_OK;
    unsigned index = find_entry(state, en);
    if (index >= state->count) return LAB_MENU_OK;
    *out = language == 1 ? state->entries[index].pt
        : state->entries[index].es;
    return LAB_MENU_OK;
}
