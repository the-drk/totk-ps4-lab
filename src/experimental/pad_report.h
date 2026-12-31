#ifndef LAB_PAD_REPORT_H
#define LAB_PAD_REPORT_H

#include "media_session.h"

#include <stdbool.h>
#include <stdint.h>

// Hosted model for decoding a synthetic 8-byte pad report into the logical
// sample used by the media session. The byte layout is a laboratory fixture,
// not the console HID report format. It does not read hardware or define an
// adapter ABI.
enum {
    LAB_PAD_REPORT_BYTES = 8,
    LAB_PAD_BUTTON_SQUARE = 1u << 0,
    LAB_PAD_BUTTON_CROSS = 1u << 1,
    LAB_PAD_BUTTON_CIRCLE = 1u << 2,
    LAB_PAD_BUTTON_TRIANGLE = 1u << 3,
    LAB_PAD_BUTTON_L1 = 1u << 4,
    LAB_PAD_BUTTON_R1 = 1u << 5,
    LAB_PAD_BUTTON_L3 = 1u << 6,
    LAB_PAD_BUTTON_R3 = 1u << 7,
    LAB_PAD_BUTTON_UP = 1u << 8,
    LAB_PAD_BUTTON_DOWN = 1u << 9,
    LAB_PAD_BUTTON_LEFT = 1u << 10,
    LAB_PAD_BUTTON_RIGHT = 1u << 11,
};

// Byte 0: face and stick buttons. Byte 1: hat 0..7 clockwise from up, 8 neutral.
// Bytes 2..5: left X, left Y, right X, right Y. Bytes 6..7: L2 and R2 triggers.
// A disconnected report clears the output and returns true without reading the
// report. Invalid input, including a hat value above 8, clears the output and
// returns false.
bool lab_pad_decode_report(const uint8_t report[LAB_PAD_REPORT_BYTES],
    bool connected, LabPadSample *out);

#endif
