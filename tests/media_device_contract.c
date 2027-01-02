#include "media_fake.h"
#include "media_device.h"
#include "experimental/audio_grain.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "media line %d: %s\n", __LINE__, #x); abort(); } } while (0)
enum { OK, REUSED, NO_USER, PAD_OPEN, READ, DISCONNECT, NO_INPUT, AUDIO_INIT, AUDIO_OPEN,
       OUTPUT, DRAIN, CLOSE, TOO_FAST, CASES };
static int fault;
static unsigned reads, writes, drains, pads, ports;
static uint64_t elapsed;
uint64_t now_us(void) { return 1 + elapsed; }
void fake_sleep(unsigned delay) { elapsed += delay; }
int sceUserServiceInitialize(void *p) {
    CHECK(!p);
    return fault == REUSED ? (int)ORBIS_USER_SERVICE_ERROR_ALREADY_INITIALIZED : 0;
}
int sceUserServiceGetInitialUser(int32_t *user) { *user = 123; return fault == NO_USER ? -1 : 0; }
int scePadInit(void) { return 0; }
int scePadOpen(int user, int type, int index, void *p) {
    CHECK(user == 123 && !type && !index && !p);
    return fault == PAD_OPEN ? -1 : 42;
}
int scePadClose(int handle) { CHECK(handle == 42); ++pads; return fault == CLOSE ? -1 : 0; }
int scePadReadState(int handle, OrbisPadData *data) {
    CHECK(handle == 42);
    ++reads;
    if (fault == READ && reads == 10) return -1;
    data->connected = reads != 4;
    data->buttons = fault != NO_INPUT && (reads == 3 || (reads == 7 && fault != DISCONNECT))
        ? ORBIS_PAD_BUTTON_CROSS : ORBIS_PAD_BUTTON_SQUARE;
    data->leftStick.x = 255;
    data->rightStick.y = 0;
    data->analogButtons.r2 = 64;
    return 0;
}
int sceAudioOutInit(void) {
    if (fault == REUSED) return (int)ORBIS_AUDIO_OUT_ERROR_ALREADY_INIT;
    return fault == AUDIO_INIT ? -1 : 0;
}
int sceAudioOutOpen(int user, int type, int index, unsigned frames, unsigned rate, unsigned format) {
    CHECK(user == 255 && !type && !index && frames == 256 && rate == 48000 && format == 1);
    return fault == AUDIO_OPEN ? -1 : 77;
}
int sceAudioOutOutput(int handle, const void *data) {
    CHECK(handle == 77);
    if (!data) { ++drains; return fault == DRAIN ? -1 : 0; }
    static const int16_t silence[512];
    CHECK(!memcmp(data, silence, sizeof(silence)));
    if (fault != TOO_FAST) elapsed += 5333;
    return ++writes == 4 && fault == OUTPUT ? -1 : 0;
}
int sceAudioOutClose(int handle) { CHECK(handle == 77); ++ports; return fault == CLOSE ? -1 : 0; }

static int16_t pattern[512 * 32];
static const void *pending;
static unsigned offset;
static int verify(int handle, const void *data) {
    CHECK(handle == 1 && (!pending || (pending != data &&
        !memcmp(pending, pattern + offset - 512, 512 * sizeof(int16_t)))));
    pending = data;
    if (data) {
        CHECK(offset < 512 * 32 && !memcmp(data, pattern + offset, 512 * sizeof(int16_t)));
        offset += 512;
    }
    return 0;
}
static void reblock(void) {
    LabGrains s = {0};
    for (unsigned i = 0; i < 512 * 32; ++i) pattern[i] = (int16_t)i;
    CHECK(!lab_grains_write(&s, verify, 1, pattern, 0, 2));
    CHECK(!lab_grains_write(&s, verify, 1, pattern, LAB_MEDIA_MAX_BUFFER + 1, 2));
    CHECK(lab_grains_write(&s, verify, 1, pattern, 240, 2));
    CHECK(!lab_grains_drain(&s, verify, 1) && !offset);
    CHECK(lab_grains_write(&s, verify, 1, pattern + 480, 16, 2));
    CHECK(offset == 512 && s.pcm.clock.played_frames == 0);
    CHECK(lab_grains_write(&s, verify, 1, pattern + 512, 5760, 2));
    CHECK(lab_grains_write(&s, verify, 1, pattern + 12032, 2176, 2));
    CHECK(offset == 512 * 32 && s.pcm.clock.played_frames == 8192 - 256);
    CHECK(lab_grains_drain(&s, verify, 1) && !pending && s.pcm.clock.played_frames == 8192);
    CHECK(!lab_grains_drain(&s, verify, 1) && !lab_grains_write(&s, verify, 1, pattern, 1, 2));
}

static void downmix(void) {
    static const int16_t surround[256 * 6] = {
        10, -10, 256, 32767, -256, 512,
        32767, -32768, 0, 0, 32767, -32768,
        0, 0, -1, -32768, 0, 0,
        0, 0, 0, 32767, 0, 0,
    };
    LabGrains s = {0};
    offset = 0;
    memset(pattern, 0, sizeof(pattern));
    pattern[0] = 10; pattern[1] = 533;
    pattern[2] = 32767; pattern[3] = -32768;
    pattern[4] = -1; pattern[5] = -1;
    CHECK(!lab_grains_write(&s, verify, 1, surround, 256, 1));
    CHECK(lab_grains_write(&s, verify, 1, surround, 256, 6));
    CHECK(lab_grains_drain(&s, verify, 1) && offset == 512);
}

int main(void) {
    reblock();
    downmix();
    for (fault = 0; fault < CASES; ++fault) {
        reads = writes = drains = pads = ports = 0;
        elapsed = 0;
        LabDeviceReport r;
        int result = lab_device_run(&r);
        CHECK(result == (fault != OK && fault != REUSED));
        CHECK(r.audio_ok == (fault < AUDIO_INIT));
        CHECK(r.pad_ok == (fault == OK || fault == REUSED || (fault >= AUDIO_INIT && fault != CLOSE)));
        CHECK(pads == (fault != NO_USER && fault != PAD_OPEN));
        CHECK(ports == (fault != AUDIO_INIT && fault != AUDIO_OPEN));
        CHECK(drains == (ports && fault != OUTPUT));
        CHECK(writes == (!ports ? 0u : fault == OUTPUT ? 4u : 3000u));
        if (fault == OUTPUT) CHECK(r.retired == 512);
        if (fault == DRAIN) CHECK(r.retired == 768000 - 256);
        if (fault == DISCONNECT) CHECK(r.presses == 1 && !r.releases);
        if (fault == OK) CHECK(r.retired == 768000 && r.connected == 3199 &&
            r.presses == 2 && r.releases == 1 && r.disconnects == 1 && r.sticks == 3 && r.triggers == 2);
    }
    puts("PASS device loop, grain ownership and fault controls");
}
