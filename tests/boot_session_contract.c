// Hosted synthetic boot. The supervisor owns the journal and verifies the
// snapshot after the worker exits. No game code, device input or GPU output.
#include "boot_checkpoint.h"
#include "media_session.h"
#include "module_manifest.h"
#include "native_image16.h"
#include "resource_cache.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { PAGE = LAB_VM16_PAGE, SIDE = 64, TICKS = 3600 * 30 };
typedef struct {
    LabNativeVm16 *vm;
    LabNativeImage16 *image;
    LabPadState pad;
    LabMediaClock clock;
    uint32_t color;
    unsigned position;
} Session;

static uint64_t now(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static uint64_t memory(const Session *s) {
    return sizeof(*s) + (s->vm ? PAGE : 0) + (s->image ? PAGE : 0);
}

static const uint64_t module[] = {16, 32};
static int identify(int corrupt) {
    const char *id = "0123456789abcdef0123456789abcdef";
    LabManifest manifest;
    LabModuleSet loaded;
    LabVersion version = {1, 4, 3};
    uint64_t digest, hash = lab_resource_checksum((const uint8_t *)module, sizeof module);
    return lab_manifest_init(&manifest, version, id) == LAB_MANIFEST_OK &&
        lab_module_set_init(&loaded, version, id) == LAB_MANIFEST_OK &&
        lab_manifest_add_module(&manifest, "fixture", sizeof module, hash, true) == LAB_MANIFEST_OK &&
        lab_module_set_add(&loaded, "fixture", sizeof module, hash ^ corrupt) == LAB_MANIFEST_OK &&
        lab_manifest_verify(&manifest, &loaded, &digest) == LAB_MANIFEST_OK;
}

static void *resource_job(void *arg) {
    Session *s = arg;
    uint32_t color = 0xff287abc;
    const uint8_t *bytes = (const uint8_t *)&color;
    LabResourceEntry entry = {1, 0, sizeof color, lab_resource_checksum(bytes, sizeof color)};
    LabResourceManifest manifest = {7, &entry, 1};
    LabResourceCache cache;
    lab_resource_cache_init(&cache, 7, LAB_RESOURCE_READ_ONE, sizeof color);
    if (lab_resource_read(&cache, 7, &manifest, bytes, sizeof color, 1,
            (uint8_t *)&s->color, sizeof s->color) != LAB_RESOURCE_OK) return NULL;
    return s;
}

static int draw(Session *s, unsigned expected) {
    uint32_t *frame = lab_vm16_base(s->vm);
    memset(frame, 0, PAGE);
    frame[s->position] = s->color;
    return frame[expected] == 0xff287abc;
}

static int playback(Session *s) {
    // The oracle follows a triangular path independently of pad decoding.
    for (unsigned i = 0; i < TICKS; ++i) {
        unsigned phase = i % (2 * (SIDE - 1));
        LabPadSample input = {.connected = true, .ly = 128, .rx = 128, .ry = 128,
                              .lx = phase < SIDE - 1 ? 255 : 0};
        lab_pad_update(&s->pad, input);
        if (s->pad.lx == 127 && s->position < SIDE - 1) ++s->position;
        else if (s->pad.lx == -127 && s->position) --s->position;
        else return 0;
        unsigned expected = phase < SIDE - 1 ? phase + 1 : 2 * (SIDE - 1) - phase - 1;
        uint64_t token = lab_media_submit(&s->clock, LAB_MEDIA_RATE / 30);
        if (!token || !lab_media_complete(&s->clock, token) ||
            s->clock.played_frames != (i + 1u) * (LAB_MEDIA_RATE / 30) ||
            !draw(s, expected)) return 0;
    }
    return s->clock.played_frames == UINT64_C(3600) * LAB_MEDIA_RATE && !s->clock.queued;
}

static int step(Session *s, unsigned n, const char *mode) {
    switch (n) {
    case 0: return getpid() > 0;
    case 1: return now() > 0;
    case 2:
        s->vm = lab_vm16_reserve(0, PAGE, 0);
        return s->vm && lab_vm16_commit(s->vm, 0, PAGE);
    case 3: return identify(!strcmp(mode, "wrong-build"));
    case 4: {
        LabNativeImageSegment16 segment = {{0, PAGE, LAB_VM16_READ}, module, sizeof module};
        const uint64_t relr[] = {0, 3};
        s->image = lab_native_image16_new_relr(0, PAGE, &segment, 1, 4096, relr, 2);
        return s->image != NULL;
    }
    case 5: {
        const uint64_t *words = lab_native_image16_base(s->image);
        return words[0] == 4112 && words[1] == 4128;
    }
    case 6: {
        pthread_t worker;
        void *result = NULL;
        if (pthread_create(&worker, NULL, resource_job, s)) return 0;
        if (pthread_join(worker, &result)) abort();
        return result == s;
    }
    case 7: return s->color == 0xff287abc;
    case 8: return lab_vm16_can_write(s->vm, 0, PAGE);
    case 9: return draw(s, 0);
    case 10:
        lab_pad_update(&s->pad, (LabPadSample){.connected = strcmp(mode, "no-pad") != 0,
                                              .buttons = 1, .lx = 128, .ly = 128});
        return s->pad.pressed == 1;
    case 11:
        lab_pad_update(&s->pad, (LabPadSample){.connected = true, .lx = 128, .ly = 128});
        return s->pad.released == 1 && lab_media_video_due(&s->clock, 0);
    case 12: return playback(s);
    default: return 0;
    }
}

static int persist(const Session *s, const char *path, const char *mode) {
    char expected[128];
    int length = snprintf(expected, sizeof expected, "synthetic-v1 position=%u samples=%llu",
                          s->position, (unsigned long long)s->clock.played_frames);
    if (length < 0 || (size_t)length >= sizeof expected) return 0;
    pid_t child = fork();
    if (child < 0) return 0;
    if (!child) {
        LabJournal save = LAB_JOURNAL_INIT;
        const char *value = !strcmp(mode, "corrupt") ? "invalid" : expected;
        _exit(lab_journal_open_new(&save, path) && lab_journal_append(&save, value) &&
              lab_journal_close(&save) ? 0 : 1);
    }
    int status;
    pid_t done;
    do { done = waitpid(child, &status, 0); } while (done < 0 && errno == EINTR);
    if (done != child || !WIFEXITED(status) || WEXITSTATUS(status)) return 0;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 0;
    char data[sizeof expected + 1];
    size_t used = 0;
    while (used < sizeof data) {
        ssize_t got = read(fd, data + used, sizeof data - used);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) { close(fd); return 0; }
        if (!got) break;
        used += (size_t)got;
    }
    if (close(fd) || used != (size_t)length + 1 || data[length] != '\n' ||
        memcmp(expected, data, (size_t)length)) return 0;

    // Restore into clean state and advance one more tick. A matching byte
    // count alone cannot show that a snapshot is usable.
    data[length] = 0;
    unsigned position;
    unsigned long long samples;
    if (sscanf(data, "synthetic-v1 position=%u samples=%llu", &position, &samples) != 2 ||
        position >= SIDE - 1 || position != s->position || samples != s->clock.played_frames) return 0;
    Session resumed = {.vm = s->vm, .color = s->color, .position = position,
                       .clock = {.played_frames = samples}};
    lab_pad_update(&resumed.pad, (LabPadSample){.connected = true, .lx = 255, .ly = 128});
    if (resumed.pad.lx != 127) return 0;
    ++resumed.position;
    uint64_t token = lab_media_submit(&resumed.clock, LAB_MEDIA_RATE / 30);
    return token && lab_media_complete(&resumed.clock, token) &&
           resumed.clock.played_frames == s->clock.played_frames + LAB_MEDIA_RATE / 30 &&
           draw(&resumed, s->position + 1);
}

int main(int argc, char **argv) {
    if (argc != 4 || (strcmp(argv[3], "complete") && strcmp(argv[3], "wrong-build") &&
        strcmp(argv[3], "no-pad") && strcmp(argv[3], "corrupt") && strcmp(argv[3], "occupied")))
        return 2;
    Session session = {0};
    LabBootCheckpoint boot = LAB_BOOT_CHECKPOINT_INIT;
    uint64_t start = now();
    if (!lab_boot_open_rehearsal(&boot, argv[1])) return 2;
    int ok = 1;
    for (unsigned n = 0; ok && n < LAB_BOOT_CHECKPOINTS; ++n) {
        if (!lab_boot_enter(&boot, n, now() - start, memory(&session))) { ok = 0; break; }
        ok = n == 13 ? persist(&session, argv[2], argv[3]) : step(&session, n, argv[3]);
        if (!lab_boot_finish(&boot, n, now() - start, memory(&session), ok ? 0 : 1)) ok = 0;
    }
    if (session.image) lab_native_image16_free(session.image);
    if (session.vm && !lab_vm16_free(session.vm)) ok = 0;
    return lab_journal_close(&boot.journal) && ok ? 0 : 1;
}
