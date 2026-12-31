#include "media_session.h"

uint64_t lab_media_submit(LabMediaClock *clock, uint32_t frames) {
    if (clock->paused || !frames || frames > LAB_MEDIA_MAX_BUFFER || clock->queued == LAB_MEDIA_QUEUE
        || clock->last_token == UINT64_MAX)
        return 0;
    unsigned tail = (clock->head + clock->queued) % LAB_MEDIA_QUEUE;
    clock->queue[tail] = (LabAudioBuffer){++clock->last_token, frames};
    ++clock->queued;
    return clock->last_token;
}

bool lab_media_complete(LabMediaClock *clock, uint64_t token) {
    if (!token) {
        if (!clock->paused && !clock->queued && clock->underruns < UINT64_MAX)
            ++clock->underruns;
        return false;
    }
    LabAudioBuffer buffer = clock->queue[clock->head];
    if (!clock->queued || token != buffer.token
        || clock->played_frames > UINT64_MAX - buffer.frames)
        return false;
    // Already submitted hardware may finish while paused. Its elapsed audio
    // still counts, but pause prevents the video presenter from consuming it.
    clock->played_frames += buffer.frames;
    clock->head = (clock->head + 1) % LAB_MEDIA_QUEUE;
    --clock->queued;
    return true;
}

void lab_media_reset(LabMediaClock *clock) {
    *clock = (LabMediaClock){.last_token = clock->last_token};
}

bool lab_media_video_due(const LabMediaClock *clock, uint64_t pts_frames) {
    return !clock->paused && pts_frames <= clock->played_frames;
}

static int stick(uint8_t raw) {
    enum { DEADZONE = 12, RANGE = 127 };
    int value = (int)raw - 128;
    if (value < -RANGE) value = -RANGE;
    if (value > DEADZONE) return (value - DEADZONE) * RANGE / (RANGE - DEADZONE);
    if (value < -DEADZONE) return (value + DEADZONE) * RANGE / (RANGE - DEADZONE);
    return 0;
}

void lab_pad_update(LabPadState *state, LabPadSample sample) {
    uint32_t previous = state->held;
    *state = (LabPadState){.connected = sample.connected};
    if (sample.connected) {
        state->held = sample.buttons;
        state->lx = stick(sample.lx);
        state->ly = -stick(sample.ly);
        state->rx = stick(sample.rx);
        state->ry = -stick(sample.ry);
        state->l2 = sample.l2;
        state->r2 = sample.r2;
    }
    state->pressed = state->held & ~previous;
    state->released = previous & ~state->held;
}
