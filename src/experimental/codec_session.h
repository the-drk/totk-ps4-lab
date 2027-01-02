// Hosted, single-owner packet playback. Caller supplies trusted fixture packets,
// timestamps in 48 kHz frames and a synchronous display callback.
#pragma once
#include "audio_grain.h"
#include <stddef.h>

typedef struct LabCodecSession LabCodecSession;
typedef bool (*LabPresentRgba)(void *context, const uint8_t *rgba, size_t bytes,
                                uint64_t pts, uint64_t retired);
typedef struct {
    uint64_t decoded, retired, presented, max_lag;
    unsigned tail_padding;
} LabCodecStats;

LabCodecSession *lab_codec_open(unsigned width, unsigned height, LabAudioOutput audio,
    int handle, LabPresentRgba present, void *context);
// Queue one visible 8-bit I420 BT.601 studio-range picture. Consume the
// previous picture before pushing another. Presentation uses retired audio.
bool lab_codec_video(LabCodecSession *s, const uint8_t *packet, size_t size, uint64_t pts);
// Pre-skip and end padding are per-packet trim counts in stereo frames.
bool lab_codec_audio(LabCodecSession *s, const uint8_t *packet, size_t size,
                     unsigned skip, unsigned padding);
// Zero-fill a partial final grain. Device padding never advances media time.
// A pending picture beyond the trimmed audio duration fails the session.
// Stop/close the audio device before freeing, including after any failure.
bool lab_codec_finish(LabCodecSession *s);
LabCodecStats lab_codec_stats(const LabCodecSession *s);
void lab_codec_free(LabCodecSession *s);
