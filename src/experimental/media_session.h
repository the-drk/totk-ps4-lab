// Asset-free 48 kHz playback and input state. A single caller owns the session.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { LAB_MEDIA_RATE = 48000, LAB_MEDIA_QUEUE = 2, LAB_MEDIA_MAX_BUFFER = 5760 };

typedef struct {
    uint64_t token;
    uint32_t frames;
} LabAudioBuffer;

typedef struct {
    LabAudioBuffer queue[LAB_MEDIA_QUEUE];
    uint64_t last_token, played_frames, underruns;
    unsigned head, queued;
    bool paused;
} LabMediaClock;

// A completion names the oldest submitted buffer. Zero signals an empty-device
// tick and never advances elapsed media time. Tokens stay unique across resets.
uint64_t lab_media_submit(LabMediaClock *clock, uint32_t frames);
bool lab_media_complete(LabMediaClock *clock, uint64_t token);
void lab_media_reset(LabMediaClock *clock);
bool lab_media_video_due(const LabMediaClock *clock, uint64_t pts_frames);

typedef struct {
    bool connected;
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2;
} LabPadSample;

typedef struct {
    bool connected;
    uint32_t held, pressed, released;
    int lx, ly, rx, ry;
    uint8_t l2, r2;
} LabPadState;

// The device adapter supplies logical button bits and unsigned stick samples.
void lab_pad_update(LabPadState *state, LabPadSample sample);
