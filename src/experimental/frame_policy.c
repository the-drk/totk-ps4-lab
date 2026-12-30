#include "frame_policy.h"
#include <stdlib.h>
enum { MAX_W = 1280, MAX_H = 720, MIN_W = 960, MIN_H = 540 };
void lab_frame_policy_init(LabFramePolicy *p) { if (!p) abort(); *p=(LabFramePolicy){MAX_W,MAX_H,1920,1080,0,0,8,45}; }
int lab_frame_policy_update(LabFramePolicy *p, double ms, int gpu) {
    if (!p || ms < 0 || ms != ms || (gpu != 0 && gpu != 1)) abort();
    int changed=0;
    if (gpu && ms > 33.333) { p->recovery_frames=0; if (++p->pressure_frames >= p->pressure_limit && p->width > MIN_W) { p->width=MIN_W; p->height=MIN_H; p->pressure_frames=0; changed=1; } }
    else { p->pressure_frames=0; if (++p->recovery_frames >= p->recovery_limit && p->width < MAX_W) { p->width=MAX_W; p->height=MAX_H; p->recovery_frames=0; changed=1; } }
    return changed;
}
