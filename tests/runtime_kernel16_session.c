// A diagnostic heat map and silent PCM buffers. No hardware or game inputs.
#include "runtime_kernel16_session.h"
#include "runtime_kernel16_loader.h"
#include "host.h"
#include "audio_grain.h"
#include <stdio.h>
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
    LabGrains output;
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

// The synthetic guest has one stream. Require the same 5 ms producer
// blocks and 256-frame sink as the standalone hardware diagnostic.
static int retire_audio(int handle, const void *data) {
    static const int16_t silence[2 * LAB_GRAIN];
    if (handle != 1 || (data && memcmp(data, silence, sizeof(silence)))) abort();
    return 0;
}

void lab_session_advance(uint8_t *out, const uint8_t *previous, unsigned generation) {
    if (generation >= SESSION_LIMIT || (generation && !lab_session_valid(previous, generation)))
        abort();
    Worker *w = mem_kernel_alloc(sizeof(*w), LAB_VM16_PAGE);
    memset(w, 0, sizeof(*w));
    State *s = &w->state;
    if (generation) memcpy(s, previous + 5, sizeof(*s));
    LabPadState pad = {.held = (uint32_t)s->held};
    LabMediaClock *clock = &w->output.pcm.clock;
    enum { BLOCK = 240, BLOCKS = TICKS * FRAMES / BLOCK };
    static const int16_t silence[BLOCK * 2];
    unsigned sent = 0;
    uint64_t max_lag = 0;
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
        uint64_t pts = ++s->ticks * FRAMES;
        while (!lab_media_video_due(clock, pts)) {
            if (sent < BLOCKS) {
                if (!lab_grains_write(&w->output, retire_audio, 1, silence, BLOCK, 2)) abort();
                ++sent;
            } else if (!lab_grains_drain(&w->output, retire_audio, 1)) abort();
        }
        uint64_t lag = clock->played_frames - pts;
        if (lag >= LAB_GRAIN) abort();
        if (lag > max_lag) max_lag = lag;
    }
    if (!w->output.drained || clock->queued || clock->underruns || max_lag != 192 ||
        clock->last_token != TICKS * FRAMES / LAB_GRAIN ||
        clock->played_frames != s->ticks * FRAMES) abort();
    printf("PASS session audio blocks=%u grains=%llu max_lag=%llu\n", sent,
        (unsigned long long)clock->last_token, (unsigned long long)max_lag);
    s->samples = clock->played_frames;
    memcpy(out, "LAB1", 4);
    out[4] = (uint8_t)shift;
    memcpy(out + 5, s, sizeof(*s));
    uint64_t digest = lab_resource_checksum(out, SESSION_BYTES - 8);
    memcpy(out + SESSION_BYTES - 8, &digest, 8);
    mem_kernel_free(w, sizeof(*w));
    if (!lab_session_valid(out, generation + 1)) abort();
}
