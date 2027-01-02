// Generate silent stereo and moving color tiles locally. No disk input.
#include "codec_fixture.h"
#include <opus/opus.h>
#include <vpx/vp8cx.h>
#include <vpx/vpx_encoder.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "codec fixture line %d: %s\n", __LINE__, #x); abort(); } } while (0)
enum { SIDE = 64, PICTURES = 60, STEP = 1600, PACKET = 960 };
typedef struct {
    LabPresentRgba forward;
    void *context;
    unsigned count;
} Display;

static unsigned submitted, drains;
static int sink(int handle, const void *data) {
    static const int16_t quiet[LAB_GRAIN * 2];
    CHECK(handle == 9 && !drains);
    if (!data) ++drains;
    else {
        CHECK(!memcmp(quiet, data, sizeof(quiet)));
        ++submitted;
    }
    return 0;
}

static bool display(void *context, const uint8_t *rgba, size_t size, uint64_t pts, uint64_t retired) {
    static const uint8_t colors[][4] = {
        {0,0,0,255}, {255,255,255,255}, {255,0,0,255}, {0,255,1,255},
        {0,0,255,255}, {255,255,0,255}, {0,255,255,255}, {255,0,254,255}
    };
    Display *d = context;
    CHECK(size == SIDE * SIDE * 4 && pts == (d->count + 1) * STEP);
    CHECK(retired == ((pts + LAB_GRAIN - 1) / LAB_GRAIN) * LAB_GRAIN);
    CHECK(retired == (submitted + drains - 1) * LAB_GRAIN);
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) {
            unsigned index = ((x / 8) + (y / 4) + d->count) % 8;
            CHECK(!memcmp(rgba + 4 * (y * SIDE + x), colors[index], 4));
        }
    ++d->count;
    return !d->forward || d->forward(d->context, rgba, size, pts, retired);
}

static void picture(vpx_image_t *img, unsigned number) {
    static const uint8_t yuv[][3] = {
        {16,128,128}, {235,128,128}, {81,90,240}, {145,54,34},
        {41,240,110}, {210,16,146}, {170,166,16}, {106,202,222}
    };
    for (unsigned p = 0; p < 3; ++p) {
        unsigned scale = p ? 2 : 1;
        for (unsigned row = 0; row < SIDE / scale; ++row)
            for (unsigned col = 0; col < SIDE / scale; ++col)
                img->planes[p][row * img->stride[p] + col] =
                    yuv[(number + col * scale / 8 + row * scale / 4) % 8][p];
    }
}

static int reject_audio(int handle, const void *data) {
    (void)handle;
    return data ? -1 : 0;
}

static bool reject_video(void *context, const uint8_t *rgba, size_t size, uint64_t pts, uint64_t retired) {
    (void)context; (void)rgba; (void)size; (void)pts; (void)retired;
    return false;
}

static bool tail_picture(void *context, const uint8_t *rgba, size_t size, uint64_t pts, uint64_t retired) {
    (void)context;
    CHECK(rgba && size == SIDE * SIDE * 4 && pts == 257 && retired == pts && drains == 1);
    return true;
}

static void controls(const uint8_t *video, size_t bytes, const uint8_t *audio, size_t length) {
    CHECK(!lab_codec_open(0, SIDE, sink, 9, display, NULL));
    CHECK(!lab_codec_open(1921, SIDE, sink, 9, display, NULL));
    LabCodecSession *s = lab_codec_open(SIDE / 2, SIDE, sink, 9, reject_video, NULL);
    CHECK(s && !lab_codec_video(s, video, bytes, 0));
    lab_codec_free(s);
    s = lab_codec_open(SIDE, SIDE, reject_audio, 9, reject_video, NULL);
    CHECK(s && !lab_codec_video(s, video, 1, 1));
    CHECK(!lab_codec_video(s, video, bytes, 0));
    lab_codec_free(s);
    s = lab_codec_open(SIDE, SIDE, reject_audio, 9, reject_video, NULL);
    CHECK(s && !lab_codec_video(s, video, bytes, 0) && !lab_codec_stats(s).presented);
    CHECK(!lab_codec_audio(s, audio, length, 0, 0));
    lab_codec_free(s);
    s = lab_codec_open(SIDE, SIDE, reject_audio, 9, reject_video, NULL);
    CHECK(s && !lab_codec_audio(s, audio, length, PACKET, 1));
    CHECK(!lab_codec_stats(s).decoded && !lab_codec_audio(s, audio, length, 0, 0));
    CHECK(lab_codec_stats(s).decoded == PACKET && !lab_codec_stats(s).retired);
    CHECK(!lab_codec_finish(s));
    lab_codec_free(s);
    s = lab_codec_open(SIDE, SIDE, sink, 9, reject_video, NULL);
    CHECK(s && lab_codec_video(s, video, bytes, PACKET));
    CHECK(lab_codec_audio(s, audio, length, 0, PACKET - LAB_GRAIN));
    CHECK(!lab_codec_finish(s) && !lab_codec_stats(s).presented);
    lab_codec_free(s);
    // The final device buffer contains one real frame and 255 padding frames.
    // A deadline even one frame beyond the media duration must stay pending.
    for (unsigned late = 0; late <= 1; ++late) {
        submitted = drains = 0;
        s = lab_codec_open(SIDE, SIDE, sink, 9, tail_picture, NULL);
        CHECK(s && lab_codec_video(s, video, bytes, 257 + late));
        CHECK(lab_codec_audio(s, audio, length, 3, PACKET - 260));
        CHECK(lab_codec_finish(s) == !late);
        LabCodecStats stats = lab_codec_stats(s);
        CHECK(submitted == 2 && drains == 1 && stats.tail_padding == 255 &&
              stats.retired == 257 && stats.presented == !late);
        lab_codec_free(s);
    }
}

void lab_codec_fixture(LabPresentRgba forward, void *context) {
    vpx_codec_enc_cfg_t cfg;
    CHECK(!vpx_codec_enc_config_default(vpx_codec_vp9_cx(), &cfg, 0));
    cfg.g_w = cfg.g_h = SIDE;
    cfg.g_timebase = (vpx_rational_t){1, 30};
    cfg.g_threads = 1;
    cfg.g_lag_in_frames = 0;
    cfg.kf_max_dist = 120;
    vpx_codec_ctx_t encoder = {0};
    CHECK(!vpx_codec_enc_init(&encoder, vpx_codec_vp9_cx(), &cfg, 0));
    CHECK(!vpx_codec_control(&encoder, VP9E_SET_LOSSLESS, 1u));
    vpx_image_t *img = vpx_img_alloc(NULL, VPX_IMG_FMT_I420, SIDE, SIDE, 32);
    CHECK(img);
    int error, delay;
    OpusEncoder *opus = opus_encoder_create(LAB_MEDIA_RATE, 2, OPUS_APPLICATION_AUDIO, &error);
    CHECK(opus && error == OPUS_OK && opus_encoder_ctl(opus, OPUS_GET_LOOKAHEAD(&delay)) == OPUS_OK);
    CHECK(delay > 0 && delay < PACKET);
    Display d = {forward, context, 0};
    LabCodecSession *s = lab_codec_open(SIDE, SIDE, sink, 9, display, &d);
    CHECK(s);
    submitted = drains = 0;
    unsigned queued = 0, inter = 0;
    for (unsigned i = 0; i <= 100; ++i) {
        static const int16_t silence[PACKET * 2];
        uint8_t audio[1500];
        int length = opus_encode(opus, silence, PACKET, audio, sizeof(audio));
        CHECK(length > 0);
        if (queued == d.count && queued < PICTURES) {
            picture(img, queued);
            CHECK(!vpx_codec_encode(&encoder, img, queued, 1, 0, VPX_DL_REALTIME));
            vpx_codec_iter_t iter = NULL;
            const vpx_codec_cx_pkt_t *pkt = vpx_codec_get_cx_data(&encoder, &iter);
            CHECK(pkt && pkt->kind == VPX_CODEC_CX_FRAME_PKT);
            const uint8_t *data = pkt->data.frame.buf;
            size_t size = pkt->data.frame.sz;
            if (!queued) {
                controls(data, size, audio, length);
                submitted = drains = 0;
            }
            if (!(pkt->data.frame.flags & VPX_FRAME_IS_KEY)) ++inter;
            CHECK(lab_codec_video(s, data, size, (++queued) * STEP));
            CHECK(!lab_codec_video(s, data, size, (queued + 1) * STEP));
            CHECK(!vpx_codec_get_cx_data(&encoder, &iter));
        }
        CHECK(lab_codec_audio(s, audio, length, i ? 0 : delay, i == 100 ? PACKET - delay : 0));
    }
    CHECK(inter && d.count == PICTURES - 1 && lab_codec_finish(s) && !lab_codec_finish(s));
    LabCodecStats stats = lab_codec_stats(s);
    CHECK(d.count == PICTURES && stats.presented == PICTURES && stats.decoded == 101 * PACKET &&
          stats.retired == 96000 && stats.max_lag == 192 && submitted == 375 && drains == 1);
    lab_codec_free(s);
    opus_encoder_destroy(opus);
    vpx_img_free(img);
    CHECK(!vpx_codec_destroy(&encoder));
    puts("PASS native Opus/VP9 playback: retired=96000 pictures=60 grains=375 max_lag=192");
}
