// Original lab adapter. Device choices informed by NX2Jaguar, see docs/NX2JAGUAR.md.
#include "media_device.h"
#include <unistd.h>
#include <string.h>
#include "probe_log.h"
#include "experimental/audio_grain.h"
#include "experimental/pad_report.h"
#ifdef LAB_MEDIA_FAKE
#include "media_fake.h"
#define delay_block() fake_sleep(5000)
#else
#include <orbis/AudioOut.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <time.h>
#define delay_block() ((void)usleep(5000))
static uint64_t now_us(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
    return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
#endif

enum { BLOCK = 240, SECONDS = 16, BLOCKS = LAB_MEDIA_RATE / BLOCK * SECONDS };
_Static_assert(BLOCKS * BLOCK % LAB_GRAIN == 0, "incomplete final output");
static const int16_t silence[BLOCK * 6];
static LabGrains stream;
static LabDeviceReport *active;

static int output(int handle, const void *data) {
    uint64_t start = now_us();
    int rc = sceAudioOutOutput(handle, data);
    uint64_t end = now_us();
    if (rc < 0) lab_probe_printf("FAIL audio_output rc=%d drain=%d\n", rc, !data);
    if (!start || end < start) return -1;
    if (end - start > active->max_output_us) active->max_output_us = end - start;
    return rc;
}

static int open_pad(void) {
    int32_t user;
    int rc = sceUserServiceInitialize(NULL);
    lab_probe_printf("user_init rc=%d\n", rc);
    if (rc && (uint32_t)rc != ORBIS_USER_SERVICE_ERROR_ALREADY_INITIALIZED) return -1;
    rc = sceUserServiceGetInitialUser(&user);
    if (rc) {
        lab_probe_printf("FAIL initial_user rc=%d\n", rc);
        return -1;
    }
    rc = scePadInit();
    lab_probe_printf("pad_init rc=%d\n", rc);
    if (rc) return -1;
    return scePadOpen(user, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);
}

static int open_audio(void) {
    int rc = sceAudioOutInit();
    lab_probe_printf("audio_init rc=%d\n", rc);
    if (rc && (uint32_t)rc != ORBIS_AUDIO_OUT_ERROR_ALREADY_INIT) return -1;
    return sceAudioOutOpen(ORBIS_USER_SERVICE_USER_ID_SYSTEM, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN,
                           0, LAB_GRAIN, LAB_MEDIA_RATE, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
}

static bool sample_pad(int handle, LabPadState *pad, LabDeviceReport *r) {
    OrbisPadData data = {0};
    int rc = scePadReadState(handle, &data);
    if (rc != 0) {
        lab_probe_printf("FAIL pad_read rc=%d\n", rc);
        return false;
    }
    ++r->reads;
    LabPadSample sample = {0};
    if (data.connected) {
        ++r->connected;
        sample.connected = true;
        sample.lx = data.leftStick.x;
        sample.ly = data.leftStick.y;
        sample.rx = data.rightStick.x;
        sample.ry = data.rightStick.y;
        sample.l2 = data.analogButtons.l2;
        sample.r2 = data.analogButtons.r2;
#define MAP(key) if (data.buttons & ORBIS_PAD_BUTTON_##key) sample.buttons |= LAB_PAD_BUTTON_##key
        MAP(CROSS); MAP(SQUARE); MAP(CIRCLE); MAP(TRIANGLE);
        MAP(UP); MAP(DOWN); MAP(LEFT); MAP(RIGHT);
        MAP(L1); MAP(R1); MAP(L3); MAP(R3);
#undef MAP
    } else if (pad->connected) {
        ++r->disconnects;
    }
    lab_pad_update(pad, sample);
    if (pad->pressed & LAB_PAD_BUTTON_CROSS) ++r->presses;
    // A disconnect clears held state but does not count as a physical release.
    if (pad->connected && (pad->released & LAB_PAD_BUTTON_CROSS)) ++r->releases;
    if (pad->lx || pad->ly) r->sticks |= 1;
    if (pad->rx || pad->ry) r->sticks |= 2;
    if (pad->l2 >= 64) r->triggers |= 1;
    if (pad->r2 >= 64) r->triggers |= 2;
    return true;
}

int lab_device_run(LabDeviceReport *r) {
    *r = (LabDeviceReport){0};
    active = r;
    memset(&stream, 0, sizeof(stream));
    LabPadState pad = {0};
    int controller = open_pad();
    lab_probe_printf("pad_open rc=%d\n", controller < 0 ? controller : 0);
    int port = open_audio();
    lab_probe_printf("audio_open rc=%d\n", port < 0 ? port : 0);
    bool polling = controller >= 0, sending = port >= 0;
    uint64_t start = now_us();
    for (unsigned i = 0; start && i < BLOCKS && (polling || sending); ++i) {
        if (polling) polling = sample_pad(controller, &pad, r);
        if (sending) sending = lab_grains_write(&stream, output, port, silence, BLOCK,
                                                i < BLOCKS / 2 ? 2 : 6);
        if (!sending) delay_block();
        if ((i + 1) % 800 == 0)
            lab_probe_printf("progress blocks=%u connected=%u presses=%u releases=%u retired=%llu\n",
                i + 1, r->connected, r->presses, r->releases,
                (unsigned long long)stream.pcm.clock.played_frames);
    }
    if (sending) sending = lab_grains_drain(&stream, output, port);
    uint64_t end = now_us();
    r->elapsed_us = start && end >= start ? end - start : 0;
    r->retired = stream.pcm.clock.played_frames;
    int audio_close = port >= 0 ? sceAudioOutClose(port) : -1;
    int pad_close = controller >= 0 ? scePadClose(controller) : -1;
    active = NULL;
    r->pad_ok = polling && !pad_close && r->reads == BLOCKS && r->connected &&
                r->presses && r->releases;
    r->audio_ok = sending && !audio_close && r->retired == BLOCKS * BLOCK &&
                  r->elapsed_us >= 15000000 && r->elapsed_us <= 18000000;
    lab_probe_printf("pad ok=%d close=%d reads=%u connected=%u disconnects=%u presses=%u releases=%u sticks=%u triggers=%u\n",
        r->pad_ok, pad_close, r->reads, r->connected, r->disconnects, r->presses, r->releases,
        r->sticks, r->triggers);
    lab_probe_printf("audio ok=%d close=%d retired=%llu elapsed_us=%llu max_output_us=%llu\n",
        r->audio_ok, audio_close, (unsigned long long)r->retired, (unsigned long long)r->elapsed_us,
        (unsigned long long)r->max_output_us);
    return r->pad_ok && r->audio_ok ? 0 : 1;
}
