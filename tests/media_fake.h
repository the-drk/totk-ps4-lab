// Only the fields consumed by the diagnostic. This is not an ABI layout.
#pragma once
#include <stdint.h>
#define ORBIS_PAD_PORT_TYPE_STANDARD 0
#define ORBIS_USER_SERVICE_USER_ID_SYSTEM 255
#define ORBIS_AUDIO_OUT_PORT_TYPE_MAIN 0
#define ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO 1
#define ORBIS_AUDIO_OUT_ERROR_ALREADY_INIT 0x8026000eu
#define ORBIS_USER_SERVICE_ERROR_ALREADY_INITIALIZED 0x80960003u
enum {
    ORBIS_PAD_BUTTON_L3 = 2, ORBIS_PAD_BUTTON_R3 = 4,
    ORBIS_PAD_BUTTON_UP = 16, ORBIS_PAD_BUTTON_RIGHT = 32,
    ORBIS_PAD_BUTTON_DOWN = 64, ORBIS_PAD_BUTTON_LEFT = 128,
    ORBIS_PAD_BUTTON_L1 = 1024, ORBIS_PAD_BUTTON_R1 = 2048,
    ORBIS_PAD_BUTTON_TRIANGLE = 4096, ORBIS_PAD_BUTTON_CIRCLE = 8192,
    ORBIS_PAD_BUTTON_CROSS = 16384, ORBIS_PAD_BUTTON_SQUARE = 32768
};
typedef struct {
    uint32_t buttons;
    struct { uint8_t x, y; } leftStick, rightStick;
    struct { uint8_t l2, r2; } analogButtons;
    uint8_t connected;
} OrbisPadData;
int sceUserServiceInitialize(void *);
int sceUserServiceGetInitialUser(int32_t *);
int scePadInit(void);
int scePadOpen(int, int, int, void *);
int scePadClose(int);
int scePadReadState(int, OrbisPadData *);
int sceAudioOutInit(void);
int sceAudioOutOpen(int, int, int, unsigned, unsigned, unsigned);
int sceAudioOutOutput(int, const void *);
int sceAudioOutClose(int);
uint64_t now_us(void);
void fake_sleep(unsigned);
