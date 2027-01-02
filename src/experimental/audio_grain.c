#include "audio_grain.h"
#include <string.h>

// Downmix adapted from NX2Jaguar runtime/host_audio_ps4.c (b62325b).
// Copyright (c) 2026 ShiroKlein. MIT, see licenses/NX2Jaguar.txt.
// FL FR FC LFE BL BR. Omit LFE, mix center and rear at ~ -3 dB.
// Signed right shift is arithmetic on the supported Jaguar and host compilers.
static int16_t mix(int32_t front, int32_t center, int32_t rear) {
    int32_t value = front + ((center * 181) >> 8) + ((rear * 181) >> 8);
    return value > INT16_MAX ? INT16_MAX : value < INT16_MIN ? INT16_MIN : (int16_t)value;
}

static bool submit(LabGrains *s, LabAudioOutput output, int handle, uint64_t next, const void *data) {
    // A successful output releases the previous buffer. This is a buffer
    // ownership clock, not a measurement of acoustic playback time.
    if (output(handle, data) < 0 ||
        (s->pending && !lab_media_complete(&s->pcm.clock, s->pending))) {
        s->failed = true;
        return false;
    }
    s->pending = next;
    return true;
}

bool lab_grains_write(LabGrains *s, LabAudioOutput output, int handle,
                      const int16_t *samples, uint32_t frames, unsigned channels) {
    if (!s || !output || !samples || (channels != 2 && channels != 6) ||
        !frames || frames > LAB_MEDIA_MAX_BUFFER ||
        s->failed || s->drained) return false;
    while (frames) {
        uint32_t room = LAB_GRAIN - s->used;
        uint32_t take = frames < room ? frames : room;
        int16_t *dest = s->partial + 2 * s->used;
        if (channels == 2) {
            memcpy(dest, samples, 2 * take * sizeof(*samples));
        } else {
            for (uint32_t i = 0; i < take; ++i) {
                const int16_t *frame = samples + 6 * i;
                dest[2 * i] = mix(frame[0], frame[2], frame[4]);
                dest[2 * i + 1] = mix(frame[1], frame[2], frame[5]);
            }
        }
        s->used += take;
        samples += channels * take;
        frames -= take;
        if (s->used != LAB_GRAIN) continue;
        unsigned tail = (s->pcm.clock.head + s->pcm.clock.queued) % LAB_MEDIA_QUEUE;
        uint64_t token = lab_pcm_enqueue(&s->pcm, s->partial, LAB_GRAIN);
        if (!token) {
            s->failed = true;
            return false;
        }
        if (!submit(s, output, handle, token, s->pcm.stereo[tail])) return false;
        s->used = 0;
    }
    return true;
}

bool lab_grains_drain(LabGrains *s, LabAudioOutput output, int handle) {
    if (!s || !output || s->failed || s->drained || s->used || !s->pending) return false;
    if (!submit(s, output, handle, 0, NULL)) return false;
    s->drained = true;
    return true;
}
