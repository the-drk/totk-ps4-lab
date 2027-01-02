#include "codec_session.h"
#include <opus/opus.h>
#include <vpx/vp8dx.h>
#include <vpx/vpx_decoder.h>
#include <stdlib.h>

struct LabCodecSession {
    OpusDecoder *opus;
    vpx_codec_ctx_t video;
    unsigned width, height;
    int16_t samples[LAB_MEDIA_MAX_BUFFER * 2];
    LabGrains grains;
    LabAudioOutput audio;
    int handle;
    LabPresentRgba present;
    void *context;
    LabCodecStats stats;
    uint64_t pts;
    bool pending, failed, finished;
    uint8_t rgba[];
};

LabCodecSession *lab_codec_open(unsigned width, unsigned height, LabAudioOutput audio,
    int handle, LabPresentRgba present, void *context) {
    if (!width || !height || width > 1920 || height > 1080 || !audio || !present) return NULL;
    LabCodecSession *s = calloc(1, sizeof(*s) + width * height * 4);
    if (!s) return NULL;
    int error;
    s->opus = opus_decoder_create(LAB_MEDIA_RATE, 2, &error);
    vpx_codec_dec_cfg_t config = {.threads = 1, .w = width, .h = height};
    if (!s->opus || error != OPUS_OK ||
        vpx_codec_dec_init(&s->video, vpx_codec_vp9_dx(), &config, 0) != VPX_CODEC_OK) {
        if (s->opus) opus_decoder_destroy(s->opus);
        free(s);
        return NULL;
    }
    s->width = width;
    s->height = height;
    s->audio = audio;
    s->handle = handle;
    s->present = present;
    s->context = context;
    return s;
}

static bool fail(LabCodecSession *s) {
    s->failed = true;
    return false;
}

static bool dispatch(LabCodecSession *s) {
    uint64_t retired = s->grains.pcm.clock.played_frames - s->stats.tail_padding;
    s->stats.retired = retired;
    if (!s->pending || retired < s->pts) return true;
    if (!s->present(s->context, s->rgba, s->width * s->height * 4, s->pts, retired))
        return fail(s);
    uint64_t lag = retired - s->pts;
    if (lag > s->stats.max_lag) s->stats.max_lag = lag;
    ++s->stats.presented;
    s->pending = false;
    return true;
}

static uint8_t channel(int value) {
    int rounded = (value + 128) / 256;
    return rounded < 0 ? 0 : rounded > 255 ? 255 : (uint8_t)rounded;
}

bool lab_codec_video(LabCodecSession *s, const uint8_t *packet, size_t size, uint64_t pts) {
    if (!s || s->failed || s->finished || s->pending || !packet || !size || size > 4u * 1024 * 1024 ||
        (s->stats.presented && pts <= s->pts)) return false;
    if (!s->stats.presented) {
        vpx_codec_stream_info_t info = {.sz = sizeof(info)};
        if (vpx_codec_peek_stream_info(vpx_codec_vp9_dx(), packet, (unsigned)size, &info) ||
            !info.is_kf || info.w != s->width || info.h != s->height) return fail(s);
    }
    if (vpx_codec_decode(&s->video, packet, (unsigned)size, NULL, 0)) return fail(s);
    vpx_codec_iter_t iter = NULL;
    vpx_image_t *image = vpx_codec_get_frame(&s->video, &iter);
    if (!image || image->fmt != VPX_IMG_FMT_I420 || image->d_w != s->width ||
        image->d_h != s->height || image->range != VPX_CR_STUDIO_RANGE ||
        (image->cs != VPX_CS_BT_601 && image->cs != VPX_CS_UNKNOWN)) return fail(s);
    uint8_t *out = s->rgba;
    for (unsigned y = 0; y < s->height; ++y) {
        const uint8_t *luma = image->planes[0] + (ptrdiff_t)y * image->stride[0];
        const uint8_t *u = image->planes[1] + (ptrdiff_t)(y / 2) * image->stride[1];
        const uint8_t *v = image->planes[2] + (ptrdiff_t)(y / 2) * image->stride[2];
        for (unsigned x = 0; x < s->width; ++x) {
            int c = 298 * (luma[x] - 16), d = u[x / 2] - 128, e = v[x / 2] - 128;
            *out++ = channel(c + 409 * e);
            *out++ = channel(c - 100 * d - 208 * e);
            *out++ = channel(c + 516 * d);
            *out++ = 255;
        }
    }
    if (vpx_codec_get_frame(&s->video, &iter)) return fail(s);
    s->pts = pts;
    s->pending = true;
    return dispatch(s);
}

bool lab_codec_audio(LabCodecSession *s, const uint8_t *packet, size_t size,
                     unsigned skip, unsigned padding) {
    if (!s || s->failed || s->finished || !packet || !size || size > 65536) return false;
    int frames = opus_packet_get_nb_samples(packet, (opus_int32)size, LAB_MEDIA_RATE);
    if (frames <= 0 || frames > LAB_MEDIA_MAX_BUFFER || skip > (unsigned)frames ||
        padding > (unsigned)frames - skip) return false;
    if (opus_decode(s->opus, packet, (opus_int32)size, s->samples, LAB_MEDIA_MAX_BUFFER, 0)
        != frames) return fail(s);
    s->stats.decoded += frames;
    // Recheck the video deadline for each released grain, even when a single
    // decoder packet spans several device buffers.
    unsigned end = (unsigned)frames - padding;
    while (skip < end) {
        unsigned n = LAB_GRAIN - s->grains.used;
        if (n > end - skip) n = end - skip;
        if (!lab_grains_write(&s->grains, s->audio, s->handle, s->samples + 2 * skip, n, 2))
            return fail(s);
        if (!dispatch(s)) return false;
        skip += n;
    }
    return true;
}

bool lab_codec_finish(LabCodecSession *s) {
    if (!s || s->failed || s->finished) return false;
    unsigned padding = 0;
    if (s->grains.used) {
        static const int16_t silence[LAB_GRAIN * 2];
        padding = LAB_GRAIN - s->grains.used;
        if (!lab_grains_write(&s->grains, s->audio, s->handle, silence, padding, 2) ||
            !dispatch(s)) return fail(s);
    }
    if (!lab_grains_drain(&s->grains, s->audio, s->handle)) return fail(s);
    s->stats.tail_padding = padding;
    if (!dispatch(s) || s->pending) return fail(s);
    s->finished = true;
    return true;
}

LabCodecStats lab_codec_stats(const LabCodecSession *s) {
    return s ? s->stats : (LabCodecStats){0};
}

void lab_codec_free(LabCodecSession *s) {
    if (!s) return;
    vpx_codec_destroy(&s->video);
    opus_decoder_destroy(s->opus);
    free(s);
}
