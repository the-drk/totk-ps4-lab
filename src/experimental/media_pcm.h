#ifndef LAB_MEDIA_PCM_H
#define LAB_MEDIA_PCM_H
#include "media_session.h"

// Single owner. Queue storage stays valid until the matching completion.
// Stop the device before resetting or destroying the session.
typedef struct {
    LabMediaClock clock;
    int16_t stereo[LAB_MEDIA_QUEUE][2 * LAB_MEDIA_MAX_BUFFER];
} LabMediaPcm;

uint64_t lab_pcm_enqueue(LabMediaPcm *pcm, const int16_t *stereo, uint32_t frames);
const int16_t *lab_pcm_front(const LabMediaPcm *pcm, LabAudioBuffer *buffer);
#endif
