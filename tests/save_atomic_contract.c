#include "save_atomic.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "save atomic contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static int expect_published(const LabSaveAtomic *state, const char *text) {
    const uint8_t *data = NULL;
    size_t bytes = 0;
    if (lab_save_atomic_published(state, &data, &bytes) != LAB_SAVE_ATOMIC_OK)
        return 0;
    return data && bytes == strlen(text) && !memcmp(data, text, bytes);
}

static int publish(LabSaveAtomic *state, const char *text,
    bool link_supported, bool link_ok, bool rename_ok) {
    size_t bytes = strlen(text);
    if (lab_save_atomic_begin(state, (const uint8_t *)text, bytes) != LAB_SAVE_ATOMIC_OK)
        return 0;
    if (lab_save_atomic_write(state, bytes) != LAB_SAVE_ATOMIC_OK) return 0;
    if (lab_save_atomic_flush(state, true) != LAB_SAVE_ATOMIC_OK) return 0;
    if (lab_save_atomic_sync(state, true) != LAB_SAVE_ATOMIC_OK) return 0;
    if (lab_save_atomic_close(state, true) != LAB_SAVE_ATOMIC_OK) return 0;
    return lab_save_atomic_publish(state, link_supported, link_ok, rename_ok)
        == LAB_SAVE_ATOMIC_OK;
}

int main(void) {
    LabSaveAtomic state;
    const uint8_t *data = NULL;
    size_t bytes = 0;
    const uint8_t blob[LAB_SAVE_ATOMIC_MAX + 1] = {1};
    const uint8_t partial[16] = {1, 2, 3, 4};
    unsigned failures = 0, rejected = 0;

    lab_save_atomic_init(&state);
    CHECK(lab_save_atomic_published(&state, &data, &bytes) == LAB_SAVE_ATOMIC_NOT_FOUND
        && !data && !bytes);
    CHECK(lab_save_atomic_begin(NULL, partial, sizeof(partial)) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_begin(&state, NULL, 1) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_begin(&state, partial, 0) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_begin(&state, blob, sizeof(blob)) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_published(&state, NULL, &bytes) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_abort(&state) == LAB_SAVE_ATOMIC_INVALID);
    rejected += 7;
    puts("PASS atomic save initial state and argument checks");

    CHECK(publish(&state, "old", true, true, false));
    CHECK(expect_published(&state, "old") && !state.temp_present);
    puts("PASS atomic save link publication");

    // An interrupted writer leaves no temporary file and keeps the old artifact.
    CHECK(lab_save_atomic_begin(&state, partial, sizeof(partial)) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_write(&state, 2) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_abort(&state) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_abort(&state) == LAB_SAVE_ATOMIC_INVALID);
    rejected++;
    CHECK(!state.temp_present && expect_published(&state, "old"));
    puts("PASS atomic save interrupted temporary file cleanup");

    // A failed flush discards the temporary file and preserves the old artifact.
    CHECK(lab_save_atomic_begin(&state, (const uint8_t *)"bad", 3) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_write(&state, 3) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_flush(&state, false) == LAB_SAVE_ATOMIC_IO);
    failures++;
    CHECK(!state.temp_present);
    CHECK(lab_save_atomic_sync(&state, true) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_publish(&state, true, true, true) == LAB_SAVE_ATOMIC_INVALID);
    rejected += 2;
    CHECK(expect_published(&state, "old"));
    puts("PASS atomic save failed flush preserves previous artifact");

    CHECK(lab_save_atomic_begin(&state, (const uint8_t *)"bad", 3) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_write(&state, 3) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_flush(&state, true) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_sync(&state, false) == LAB_SAVE_ATOMIC_IO);
    failures++;
    CHECK(!state.temp_present && expect_published(&state, "old"));
    puts("PASS atomic save failed sync preserves previous artifact");

    CHECK(lab_save_atomic_begin(&state, (const uint8_t *)"bad", 3) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_write(&state, 3) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_flush(&state, true) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_sync(&state, true) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_close(&state, false) == LAB_SAVE_ATOMIC_IO);
    failures++;
    CHECK(!state.temp_present && expect_published(&state, "old"));
    puts("PASS atomic save failed close preserves previous artifact");

    // A closed temporary file without sync or complete writes is rejected.
    CHECK(lab_save_atomic_begin(&state, (const uint8_t *)"new", 3) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_begin(&state, (const uint8_t *)"new", 3) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_write(&state, 0) == LAB_SAVE_ATOMIC_INVALID);
    CHECK(lab_save_atomic_write(&state, 4) == LAB_SAVE_ATOMIC_INVALID);
    rejected += 3;
    CHECK(lab_save_atomic_write(&state, 1) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_flush(&state, true) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_close(&state, true) == LAB_SAVE_ATOMIC_OK);
    CHECK(lab_save_atomic_publish(&state, true, true, true) == LAB_SAVE_ATOMIC_INVALID);
    rejected++;
    CHECK(lab_save_atomic_abort(&state) == LAB_SAVE_ATOMIC_OK);
    CHECK(expect_published(&state, "old"));
    puts("PASS atomic save short write and skipped sync rejected");

    // An unsupported link falls back to rename.
    CHECK(publish(&state, "fallback", false, false, true));
    CHECK(expect_published(&state, "fallback") && !state.temp_present);
    puts("PASS atomic save unsupported link falls back to rename");

    // A supported link failure does not fall back, and a failed rename keeps
    // the previous artifact.
    CHECK(!publish(&state, "linkerror", true, false, true));
    failures++;
    CHECK(!state.temp_present && expect_published(&state, "fallback"));
    CHECK(!publish(&state, "renameerror", false, true, false));
    failures++;
    CHECK(!state.temp_present && expect_published(&state, "fallback"));
    puts("PASS atomic save failed link and rename preserve previous artifact");

    CHECK(publish(&state, "new", true, true, true));
    CHECK(expect_published(&state, "new") && !state.temp_present);
    printf("PASS atomic save contract: failures=%u rejected=%u published=%zu\n",
        failures, rejected, state.published_bytes);
    return 0;
}
