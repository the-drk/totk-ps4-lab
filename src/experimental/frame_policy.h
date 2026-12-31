#ifndef LAB_FRAME_POLICY_H
#define LAB_FRAME_POLICY_H
typedef struct {
    int width, height, ui_width, ui_height;
    unsigned tier, pressure_frames, recovery_frames;
} LabFramePolicy;

void lab_frame_policy_init(LabFramePolicy *policy);
// Returns one when the scene tier changes. Call once per measured frame with
// its elapsed time and a GPU-bound classification from the telemetry source.
int lab_frame_policy_update(LabFramePolicy *policy, double frame_ms, int gpu_bound);
#endif
