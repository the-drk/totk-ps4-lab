// Asset-free, single-user PS4 device check. No music or game data.
#include "diagnostic_screen.h"
#include "media_device.h"
#include "probe_log.h"
#include "ps4_kit.h"
#include <unistd.h>

int main() {
    lab_probe_log_start("media-device.log");
    lab_probe_puts("media_device schema=1 rate=48000 grain=256 silent=1");
    bool screen = lab_screen_open() &&
        lab_screen_update("PRESS AND RELEASE CROSS - MOVE STICKS - L2 R2", 0, 0, false, 2);
    LabDeviceReport report{};
    int result = lab_device_run(&report);
    unsigned failures = (!report.pad_ok) + (!report.audio_ok);
    const char *status = !report.pad_ok ? (report.audio_ok ? "CHECK PAD" : "CHECK PAD AND AUDIO")
                                        : (report.audio_ok ? "PAD AND AUDIO OK" : "CHECK AUDIO");
    if (screen) screen = lab_screen_update(status, 2, failures, false, 2);
    lab_probe_printf("%s media_device screen=%d\n", result ? "FAIL" : "PASS", screen);
    lab_probe_log_close();
    if (screen) sleep(3);
    ps4_kit_exit(result);
}
