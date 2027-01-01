#include "ffmpeg_bridge.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/version.h>
#include <stdio.h>
#include <string.h>

static int clamp_threads(int threads) {
    if (threads < 1) return 1;
    if (threads > 8) return 8;
    return threads;
}

S2K_FF_API const char *smart2k_ff_version_string(void) {
    return av_version_info();
}

S2K_FF_API void smart2k_ff_query_caps(Smart2KFFmpegCaps *out_caps) {
    if (!out_caps) return;
    memset(out_caps, 0, sizeof(*out_caps));

    out_caps->has_hevc = (avcodec_find_decoder_by_name("hevc") != NULL);
    out_caps->has_hevc_mediacodec = (avcodec_find_decoder_by_name("hevc_mediacodec") != NULL);
    out_caps->has_h264 = (avcodec_find_decoder_by_name("h264") != NULL);
    out_caps->has_h264_mediacodec = (avcodec_find_decoder_by_name("h264_mediacodec") != NULL);
    out_caps->has_libdav1d = (avcodec_find_decoder_by_name("libdav1d") != NULL);
    out_caps->has_av1_mediacodec = (avcodec_find_decoder_by_name("av1_mediacodec") != NULL);
    out_caps->has_vp9 = (avcodec_find_decoder_by_name("vp9") != NULL);
    out_caps->has_vp9_mediacodec = (avcodec_find_decoder_by_name("vp9_mediacodec") != NULL);
    out_caps->has_vp8 = (avcodec_find_decoder_by_name("vp8") != NULL);
    out_caps->has_vp8_mediacodec = (avcodec_find_decoder_by_name("vp8_mediacodec") != NULL);
    out_caps->has_eac3 = (avcodec_find_decoder_by_name("eac3") != NULL);
    out_caps->has_truehd = (avcodec_find_decoder_by_name("truehd") != NULL);

    out_caps->has_matroska_demuxer = (av_find_input_format("matroska") != NULL ||
                                      av_find_input_format("matroska,webm") != NULL);
    out_caps->has_mov_demuxer = (av_find_input_format("mov,mp4,m4a,3gp,3g2,mj2") != NULL ||
                                 av_find_input_format("mov") != NULL);

    void *iter = NULL;
    const AVCodec *codec = NULL;
    while ((codec = av_codec_iterate(&iter)) != NULL) {
        if (av_codec_is_encoder(codec)) {
            out_caps->encoder_count++;
        }
    }

    iter = NULL;
    const AVOutputFormat *ofmt = NULL;
    while ((ofmt = av_muxer_iterate(&iter)) != NULL) {
        out_caps->muxer_count++;
    }
}

static const AVCodec *select_decoder(const char *codec_name, int want_hw, int *out_actual_hw) {
    if (out_actual_hw) *out_actual_hw = 0;
    if (!codec_name) return NULL;

    /* AV1 on Snapdragon 695: NEVER attempt MediaCodec hardware AV1 decoding. */
    if (strcmp(codec_name, "av1") == 0 || strcmp(codec_name, "libdav1d") == 0) {
        return avcodec_find_decoder_by_name("libdav1d");
    }

    if (want_hw) {
        char hw_name[64];
        snprintf(hw_name, sizeof(hw_name), "%s_mediacodec", codec_name);
        const AVCodec *hw = avcodec_find_decoder_by_name(hw_name);
        if (hw) {
            if (out_actual_hw) *out_actual_hw = 1;
            return hw;
        }
    }

    return avcodec_find_decoder_by_name(codec_name);
}

S2K_FF_API int smart2k_ff_open_video_decoder(
        const char *codec_name,
        int use_hardware,
        int max_threads,
        int enable_film_grain,
        int lowres,
        int source_w,
        int source_h,
        void **out_avctx,
        Smart2KDecoderStatus *out_status) {
    if (!codec_name || !out_avctx) return AVERROR(EINVAL);
    *out_avctx = NULL;

    int actual_hw = 0;
    const AVCodec *dec = select_decoder(codec_name, use_hardware, &actual_hw);
    if (!dec) return AVERROR_DECODER_NOT_FOUND;

    AVCodecContext *ctx = avcodec_alloc_context3(dec);
    if (!ctx) return AVERROR(ENOMEM);

    int threads = clamp_threads(max_threads);
    ctx->thread_count = actual_hw ? 0 : threads;
    ctx->width = source_w;
    ctx->height = source_h;

    /*
     * lowres policy:
     * Android MediaCodec hardware decoders do NOT guarantee support for FFmpeg's lowres=1.
     * Only pass lowres when decoding in software AND decoder advertises max_lowres >= lowres.
     */
    int applied_lowres = 0;
    if (!actual_hw && lowres > 0 && dec->max_lowres >= lowres) {
        ctx->lowres = lowres;
        applied_lowres = lowres;
    }

    int grain_disabled = 0;
    if (strcmp(dec->name, "libdav1d") == 0) {
        /*
         * In FFmpeg 9.1 libdav1d.c:
         * s.apply_grain = !(c->export_side_data & AV_CODEC_EXPORT_DATA_FILM_GRAIN);
         * Exporting film grain side data disables CPU grain synthesis cleanly without
         * relying on the deprecated "filmgrain" AVOption.
         */
        if (!enable_film_grain) {
            ctx->export_side_data |= AV_CODEC_EXPORT_DATA_FILM_GRAIN;
            grain_disabled = 1;
        } else {
            ctx->export_side_data &= ~AV_CODEC_EXPORT_DATA_FILM_GRAIN;
        }
    }

    int err = avcodec_open2(ctx, dec, NULL);
    if (err < 0) {
        avcodec_free_context(&ctx);
        /* If MediaCodec fails to initialize on a given device/profile, fallback to software. */
        if (actual_hw && strcmp(codec_name, "av1") != 0) {
            return smart2k_ff_open_video_decoder(codec_name, 0, max_threads,
                                                 enable_film_grain, lowres,
                                                 source_w, source_h,
                                                 out_avctx, out_status);
        }
        return err;
    }

    *out_avctx = ctx;

    if (out_status) {
        memset(out_status, 0, sizeof(*out_status));
        out_status->requested_lowres = lowres;
        out_status->requested_hw = use_hardware ? 1 : 0;
        out_status->actual_hw = actual_hw;
        out_status->source_w = source_w;
        out_status->source_h = source_h;
        out_status->decoded_w = ctx->width;
        out_status->decoded_h = ctx->height;
        out_status->lowres_effective = applied_lowres;
        out_status->film_grain_disabled = grain_disabled;
        out_status->threads_used = ctx->thread_count;
        snprintf(out_status->decoder_name, sizeof(out_status->decoder_name), "%s", dec->name);
    }
    return 0;
}

S2K_FF_API int smart2k_ff_verify_decoded_dims(
        const void *avframe_ptr,
        int source_w,
        int source_h,
        int requested_lowres,
        int using_hardware,
        Smart2KDecoderStatus *io_status) {
    if (!avframe_ptr) return AVERROR(EINVAL);
    const AVFrame *frame = (const AVFrame *)avframe_ptr;

    int is_reduced = (source_w > 0 && frame->width > 0 && frame->width < source_w) ||
                     (source_h > 0 && frame->height > 0 && frame->height < source_h);

    if (io_status) {
        io_status->decoded_w = frame->width;
        io_status->decoded_h = frame->height;
        io_status->source_w = source_w;
        io_status->source_h = source_h;
        io_status->requested_lowres = requested_lowres;
        io_status->actual_hw = using_hardware ? 1 : 0;
        io_status->lowres_effective = (requested_lowres > 0 && is_reduced) ? 1 : 0;
    }
    return is_reduced ? 1 : 0;
}

S2K_FF_API void smart2k_ff_close_decoder(void **io_avctx) {
    if (!io_avctx || !*io_avctx) return;
    AVCodecContext *ctx = (AVCodecContext *)(*io_avctx);
    avcodec_free_context(&ctx);
    *io_avctx = NULL;
}
