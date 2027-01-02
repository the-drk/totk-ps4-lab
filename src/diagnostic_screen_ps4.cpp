// Original fixed-font diagnostic display. Owns two linear VideoOut buffers until
// shell-managed process exit; never releases a buffer still scanned by hardware.
#include "diagnostic_screen.h"
#include <orbis/VideoOut.h>
#include <orbis/SystemService.h>
#include <orbis/libkernel.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <time.h>
#include <unistd.h>

namespace {
constexpr unsigned width = 1920, height = 1080;
constexpr size_t buffer_bytes = (width * height * 4 + 65535) & ~size_t(65535);
int video = -1, next_buffer;
uint32_t *buffers[2];
int64_t serial;
// Five columns, low bit at the top. Original small uppercase alphabet/digits.
constexpr unsigned char glyphs[][5] = {
 {126,17,17,17,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
 {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
 {65,65,127,65,65},{32,64,64,64,63},{127,8,20,34,65},{127,64,64,64,64},
 {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
 {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
 {63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},{99,20,8,20,99},
 {3,4,120,4,3},{97,81,73,69,67},
 {62,81,73,69,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
 {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},
 {54,73,73,73,54},{38,73,73,73,62}
};
void text(uint32_t *pixels, unsigned x, unsigned y, const char *s, uint32_t color, unsigned scale = 4) {
    const unsigned start = x;
    for (; *s; ++s) {
        unsigned char c = static_cast<unsigned char>(*s);
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c == '\n') { x = start; y += 10 * scale; continue; }
        const unsigned char *glyph = c >= 'A' && c <= 'Z' ? glyphs[c - 'A']
            : c >= '0' && c <= '9' ? glyphs[26 + c - '0'] : nullptr;
        for (unsigned col = 0; col < 5; ++col) for (unsigned row = 0; row < 7; ++row) {
            bool on = glyph ? (glyph[col] & (1u << row)) != 0
                : c == '-' ? row == 3 : c == '/' ? row + col == 5
                : c == ':' ? col == 2 && (row == 2 || row == 5) : false;
            if (on) for (unsigned dy = 0; dy < scale; ++dy) for (unsigned dx = 0; dx < scale; ++dx)
                if (x + col * scale + dx < width && y + row * scale + dy < height)
                    pixels[(y + row * scale + dy) * width + x + col * scale + dx] = color;
        }
        x += 6 * scale;
    }
}
bool wait_flip() {
    if (!serial) return true;
    // Bounded wait: do not overwrite either buffer after an unknown flip state.
    for (unsigned i = 0; i < 2000; ++i) {
        OrbisVideoOutFlipStatus status{};
        if (sceVideoOutGetFlipStatus(video, &status) < 0) return false;
        if (status.flipArg == serial && status.numFlipPending == 0) return true;
        usleep(1000);
    }
    return false;
}
}

bool lab_screen_open() {
    if (video >= 0) return false;
    video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, nullptr);
    if (video < 0) return false;
    off_t physical;
    void *mapping = nullptr;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), 2 * buffer_bytes,
            65536, 3, &physical) < 0) return false;
    // CPU read/write plus GPU read/write, write-combined direct memory.
    if (sceKernelMapDirectMemory(&mapping, 2 * buffer_bytes, 0x33, 0, physical, 65536) < 0) {
        (void)sceKernelReleaseDirectMemory(physical, 2 * buffer_bytes);
        return false;
    }
    buffers[0] = static_cast<uint32_t *>(mapping);
    buffers[1] = reinterpret_cast<uint32_t *>(static_cast<unsigned char *>(mapping) + buffer_bytes);
    void *addresses[] = {buffers[0], buffers[1]};
    OrbisVideoOutBufferAttribute attributes{};
    sceVideoOutSetBufferAttribute(&attributes, ORBIS_VIDEO_OUT_PIXEL_FORMAT_A8B8G8R8_SRGB,
        ORBIS_VIDEO_OUT_TILING_MODE_LINEAR, ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9, width, height, width);
    if (sceVideoOutRegisterBuffers(video, 12, addresses, 2, &attributes) < 0) return false;
    return lab_screen_update("STARTING", 0, 0, false);
}

bool lab_screen_update(const char *suite, unsigned completed, unsigned failures, bool persistence_error, unsigned total) {
    if (video < 0 || !buffers[0] || !wait_flip()) return false;
    uint32_t *pixels = buffers[next_buffer];
    for (unsigned i = 0; i < width * height; ++i) pixels[i] = 0xff241408;
    constexpr uint32_t white = 0xffeeeeee, cyan = 0xffeedd44;
    text(pixels, 192, 108, "RECOMP PLATFORM LAB", white, 7);
    text(pixels, 192, 200, "ASSET-FREE DIAGNOSTIC 00.01 - NO GAME RUNTIME", cyan);
    const char *state = failures || persistence_error ? "FAILED" : completed == total ? "COMPLETED" : "RUNNING";
    text(pixels, 192, 340, state, failures || persistence_error ? 0xff6666ff : cyan, 6);
    text(pixels, 192, 440, suite, white);
    char counts[96];
    std::snprintf(counts, sizeof(counts), "RESULTS: %u / %u    FAILURES: %u", completed, total, failures);
    text(pixels, 192, 520, counts, white);
    text(pixels, 192, 600, persistence_error ? "PERSISTENCE: ERROR" : "PERSISTENCE: NO ERROR REPORTED", white);
#ifdef LAB_MEDIA_SCREEN
    text(pixels, 192, 760, "RESULTS: /DATA/TOTK-PS4-LAB/MEDIA-DEVICE.LOG", white, 3);
#else
    text(pixels, 192, 760, "RESULTS: /DATA/TOTK-PS4-LAB/DIAGNOSTIC.JSONL", white, 3);
#endif
    text(pixels, 192, 820, "THIS BUILD DOES NOT LOAD GAMES SAVES OR GAME ASSETS", white, 3);
    __asm__ volatile("sfence" ::: "memory");
    const int64_t tag = serial ? serial + 1 : INT64_C(0x52500001);
    if (sceVideoOutSubmitFlip(video, 12 + next_buffer, ORBIS_VIDEO_OUT_FLIP_VSYNC, tag) < 0) return false;
    serial = tag;
    next_buffer ^= 1;
    if (!wait_flip()) return false;
    (void)sceSystemServiceHideSplashScreen();
    return true;
}
