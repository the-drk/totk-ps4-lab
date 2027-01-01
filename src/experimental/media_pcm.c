#include "media_pcm.h"
#include <string.h>

uint64_t lab_pcm_enqueue(LabMediaPcm *pcm, const int16_t *stereo, uint32_t frames) {
    if (!pcm || !stereo) return 0;
    unsigned tail = (pcm->clock.head + pcm->clock.queued) % LAB_MEDIA_QUEUE;
    uint64_t token = lab_media_submit(&pcm->clock, frames);
    if (token) memmove(pcm->stereo[tail], stereo, frames * 2 * sizeof(*stereo));
    return token;
}

const int16_t *lab_pcm_front(const LabMediaPcm *pcm, LabAudioBuffer *buffer) {
    if (!buffer) return NULL;
    *buffer = (LabAudioBuffer){0};
    if (!pcm || !pcm->clock.queued) return NULL;
    *buffer = pcm->clock.queue[pcm->clock.head];
    return pcm->stereo[pcm->clock.head];
}
