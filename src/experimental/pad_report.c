#include "pad_report.h"

#include <stddef.h>

bool lab_pad_decode_report(const uint8_t report[LAB_PAD_REPORT_BYTES],
    bool connected, LabPadSample *out) {
    if (!out) return false;
    *out = (LabPadSample){0};
    if (!connected) return true;
    if (!report) return false;
    uint8_t hat = report[1];
    if (hat > 8) return false;
    uint32_t buttons = report[0];
    switch (hat) {
        case 0: buttons |= LAB_PAD_BUTTON_UP; break;
        case 1: buttons |= LAB_PAD_BUTTON_UP | LAB_PAD_BUTTON_RIGHT; break;
        case 2: buttons |= LAB_PAD_BUTTON_RIGHT; break;
        case 3: buttons |= LAB_PAD_BUTTON_DOWN | LAB_PAD_BUTTON_RIGHT; break;
        case 4: buttons |= LAB_PAD_BUTTON_DOWN; break;
        case 5: buttons |= LAB_PAD_BUTTON_DOWN | LAB_PAD_BUTTON_LEFT; break;
        case 6: buttons |= LAB_PAD_BUTTON_LEFT; break;
        case 7: buttons |= LAB_PAD_BUTTON_UP | LAB_PAD_BUTTON_LEFT; break;
        default: break;
    }
    out->connected = true;
    out->buttons = buttons;
    out->lx = report[2];
    out->ly = report[3];
    out->rx = report[4];
    out->ry = report[5];
    out->l2 = report[6];
    out->r2 = report[7];
    return true;
}
