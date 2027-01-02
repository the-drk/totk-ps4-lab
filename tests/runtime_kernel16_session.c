// A diagnostic heat map and silent PCM buffers. No hardware or game inputs.
#include "runtime_kernel16_session.h"
#include "runtime_kernel16_loader.h"
#include "host.h"
#include "media_pcm.h"
#include "pad_report.h"
#include "resource_cache.h"
#include <stdlib.h>
#include <string.h>

enum { TICKS = 36000, FRAMES = LAB_MEDIA_RATE / 30, CELLS = LAB_VM16_PAGE / 4 };
// The first save splits a two-tick press. Losing held state on restart
// would emit a second press and move the cursor an extra row.
enum { PERIOD = 97, FIRST_PRESS = 12, OFFSET = PERIOD - FIRST_PRESS };
static unsigned buttons(uint64_t tick) {
    return (tick + OFFSET) % PERIOD < 2 ? LAB_PAD_BUTTON_CROSS : 0;
}

typedef struct {
    uint32_t visits[CELLS];
    uint64_t ticks, samples, cursor, presses, held;
} State;
_Static_assert(sizeof(State) + 5 + 8 == SESSION_BYTES, "unexpected session padding");

typedef struct {
    State state;
    LabMediaPcm pcm;
    int16_t silence[FRAMES * 2];
} Worker;

bool lab_session_valid(const uint8_t *bytes, unsigned generation) {
    if (!bytes || !generation || generation > SESSION_LIMIT ||
        memcmp(bytes, "LAB1", 4) || bytes[4] != lab_kernel16_shift()) return false;
    uint64_t digest;
    memcpy(&digest, bytes + SESSION_BYTES - 8, 8);
    if (digest != lab_resource_checksum(bytes, SESSION_BYTES - 8)) return false;
    State *s = mem_kernel_alloc(sizeof(*s), LAB_VM16_PAGE);
    memcpy(s, bytes + 5, sizeof(*s));
    uint64_t total = 0;
    for (unsigned i = 0; i < CELLS; ++i) total += s->visits[i];
    bool ok = s->ticks == generation * TICKS && total == s->ticks &&
        s->samples == s->ticks * FRAMES && s->cursor < CELLS &&
        s->presses == (s->ticks + OFFSET - 1) / PERIOD &&
        s->held == buttons(s->ticks - 1);
    mem_kernel_free(s, sizeof(*s));
    return ok;
}

void lab_session_advance(uint8_t *out, const uint8_t *previous, unsigned generation) {
    if (generation >= SESSION_LIMIT || (generation && !lab_session_valid(previous, generation)))
        abort();
    Worker *w = mem_kernel_alloc(sizeof(*w), LAB_VM16_PAGE);
    memset(w, 0, sizeof(*w));
    State *s = &w->state;
    if (generation) memcpy(s, previous + 5, sizeof(*s));
    LabPadState pad = {.held = (uint32_t)s->held};
    LabMediaClock *clock = &w->pcm.clock;
    clock->played_frames = s->samples;
    unsigned shift = lab_kernel16_shift();
    for (unsigned i = 0; i < TICKS; ++i) {
        uint8_t report[8] = {buttons(s->ticks), 8,
            (s->ticks >> shift) & 1 ? 0 : 255, 128, 128, 128, 0, 0};
        LabPadSample sample;
        if (!lab_pad_decode_report(report, true, &sample)) abort();
        lab_pad_update(&pad, sample);
        if (pad.lx != 127 && pad.lx != -127) abort();
        if (pad.pressed & LAB_PAD_BUTTON_CROSS) {
            ++s->presses;
            s->cursor += 64;
        }
        s->cursor = (s->cursor + (pad.lx > 0 ? 1 : CELLS - 1)) % CELLS;
        ++s->visits[s->cursor];
        s->held = pad.held;
        uint64_t token = lab_pcm_enqueue(&w->pcm, w->silence, FRAMES);
        LabAudioBuffer front;
        const int16_t *samples = lab_pcm_front(&w->pcm, &front);
        uint64_t pts = ++s->ticks * FRAMES;
        if (!token || !samples || front.token != token || front.frames != FRAMES ||
            memcmp(samples, w->silence, sizeof(w->silence)) || lab_media_video_due(clock, pts) ||
            !lab_media_complete(clock, token) || !lab_media_video_due(clock, pts) ||
            clock->played_frames != pts || clock->queued || clock->underruns) abort();
    }
    s->samples = clock->played_frames;
    memcpy(out, "LAB1", 4);
    out[4] = (uint8_t)shift;
    memcpy(out + 5, s, sizeof(*s));
    uint64_t digest = lab_resource_checksum(out, SESSION_BYTES - 8);
    memcpy(out + SESSION_BYTES - 8, &digest, 8);
    mem_kernel_free(w, sizeof(*w));
    if (!lab_session_valid(out, generation + 1)) abort();
}
