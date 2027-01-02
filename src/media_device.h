#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t reads, connected, disconnects, presses, releases, sticks, triggers;
    uint64_t retired, elapsed_us, max_output_us;
    int pad_ok, audio_ok;
} LabDeviceReport;

// One launch per process on PS4. Output is silent. No user identifiers logged.
int lab_device_run(LabDeviceReport *report);
#ifdef __cplusplus
}
#endif
