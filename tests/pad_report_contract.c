#include "pad_report.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "pad report contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabPadSample sample = {0};
    unsigned decoded = 0, rejected = 0;
    const uint8_t neutral[LAB_PAD_REPORT_BYTES] = {0, 8, 128, 128, 128, 128, 0, 0};

    CHECK(!lab_pad_decode_report(neutral, true, NULL));
    rejected++;
    CHECK(!lab_pad_decode_report(NULL, true, &sample));
    rejected++;
    CHECK(lab_pad_decode_report(NULL, false, &sample));
    decoded++;

    CHECK(lab_pad_decode_report(neutral, true, &sample));
    CHECK(sample.connected && sample.buttons == 0 && sample.lx == 128 && sample.ly == 128
        && sample.rx == 128 && sample.ry == 128 && sample.l2 == 0 && sample.r2 == 0);
    decoded++;
    puts("PASS pad report neutral sample and null checks");

    LabPadState state = {0};
    lab_pad_update(&state, sample);
    CHECK(state.connected && !state.held && !state.lx && !state.ly && !state.rx && !state.ry);

    const uint8_t pressed[LAB_PAD_REPORT_BYTES] = {
        LAB_PAD_BUTTON_SQUARE | LAB_PAD_BUTTON_CROSS | LAB_PAD_BUTTON_TRIANGLE
            | LAB_PAD_BUTTON_L1,
        1, 255, 0, 136, 116, 32, 255,
    };
    CHECK(lab_pad_decode_report(pressed, true, &sample));
    CHECK(sample.connected
        && sample.buttons == (LAB_PAD_BUTTON_SQUARE | LAB_PAD_BUTTON_CROSS
            | LAB_PAD_BUTTON_TRIANGLE | LAB_PAD_BUTTON_L1 | LAB_PAD_BUTTON_UP
            | LAB_PAD_BUTTON_RIGHT)
        && !(sample.buttons & (LAB_PAD_BUTTON_CIRCLE | LAB_PAD_BUTTON_DOWN
            | LAB_PAD_BUTTON_LEFT))
        && sample.lx == 255 && sample.ly == 0 && sample.rx == 136 && sample.ry == 116
        && sample.l2 == 32 && sample.r2 == 255);
    decoded++;
    lab_pad_update(&state, sample);
    CHECK(state.held == sample.buttons && state.lx == 127 && state.ly == 127
        && state.rx == 0 && state.ry == 0 && state.l2 == 32 && state.r2 == 255);
    puts("PASS pad report buttons, hat, axes and triggers");

    static const uint32_t expected[8] = {
        LAB_PAD_BUTTON_UP,
        LAB_PAD_BUTTON_UP | LAB_PAD_BUTTON_RIGHT,
        LAB_PAD_BUTTON_RIGHT,
        LAB_PAD_BUTTON_DOWN | LAB_PAD_BUTTON_RIGHT,
        LAB_PAD_BUTTON_DOWN,
        LAB_PAD_BUTTON_DOWN | LAB_PAD_BUTTON_LEFT,
        LAB_PAD_BUTTON_LEFT,
        LAB_PAD_BUTTON_UP | LAB_PAD_BUTTON_LEFT,
    };
    for (unsigned hat = 0; hat < 8; hat++) {
        uint8_t report[LAB_PAD_REPORT_BYTES] = {0, (uint8_t)hat, 128, 128, 128, 128, 0, 0};
        CHECK(lab_pad_decode_report(report, true, &sample));
        CHECK(sample.buttons == expected[hat]);
        decoded++;
    }
    puts("PASS pad report eight-way hat mapping");

    const uint8_t bad_hat[LAB_PAD_REPORT_BYTES] = {0xFF, 9, 1, 2, 3, 4, 5, 6};
    CHECK(!lab_pad_decode_report(bad_hat, true, &sample));
    CHECK(!sample.connected && sample.buttons == 0 && sample.l2 == 0);
    rejected++;
    const uint8_t reserved_hat[LAB_PAD_REPORT_BYTES] = {0, 0x18, 128, 128, 128, 128, 0, 0};
    CHECK(!lab_pad_decode_report(reserved_hat, true, &sample));
    rejected++;
    const uint8_t stale[LAB_PAD_REPORT_BYTES] = {0xFF, 1, 255, 255, 255, 255, 255, 255};
    CHECK(lab_pad_decode_report(stale, false, &sample));
    CHECK(!sample.connected && sample.buttons == 0 && sample.lx == 0 && sample.l2 == 0);
    lab_pad_update(&state, sample);
    CHECK(!state.connected && !state.held && !state.lx && !state.l2);
    puts("PASS pad report invalid hat and disconnect clearing");

    printf("PASS pad report contract: decoded=%u rejected=%u\n", decoded, rejected);
    return 0;
}
