// One producer, synchronous output. The device may retain the most recent
// buffer until the next successful call. Drain before releasing this object.
#pragma once
#include "media_pcm.h"

enum { LAB_GRAIN = 256 };
typedef int (*LabAudioOutput)(int handle, const void *stereo);
typedef struct {
    LabMediaPcm pcm;
    int16_t partial[LAB_GRAIN * 2];
    uint32_t used;
    uint64_t pending;
    bool failed, drained;
} LabGrains;

// Zero-initialize before opening a stream. A failed device is terminal.
// Interleaved S16 stereo or FL FR FC LFE BL BR at 48 kHz.
// Only full grains reach the sink. Refuse drain with a partial tail.
bool lab_grains_write(LabGrains *stream, LabAudioOutput output, int handle,
                      const int16_t *samples, uint32_t frames, unsigned channels);
bool lab_grains_drain(LabGrains *stream, LabAudioOutput output, int handle);
