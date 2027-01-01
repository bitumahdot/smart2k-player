#ifndef SMART2K_FFMPEG_BRIDGE_H
#define SMART2K_FFMPEG_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define S2K_FF_API __attribute__((visibility("default")))
#else
#  define S2K_FF_API
#endif

typedef struct {
    int has_hevc;
    int has_hevc_mediacodec;
    int has_h264;
    int has_h264_mediacodec;
    int has_libdav1d;
    int has_av1_mediacodec; /* Must remain 0 on Snapdragon 695 */
    int has_vp9;
    int has_vp9_mediacodec;
    int has_vp8;
    int has_vp8_mediacodec;
    int has_eac3;
    int has_truehd;
    int has_matroska_demuxer;
    int has_mov_demuxer;
    int encoder_count;
    int muxer_count;
} Smart2KFFmpegCaps;

typedef struct {
    int requested_lowres;
    int requested_hw;
    int actual_hw;
    int decoded_w;
    int decoded_h;
    int source_w;
    int source_h;
    int lowres_effective;
    int film_grain_disabled;
    int threads_used;
    char decoder_name[64];
} Smart2KDecoderStatus;

S2K_FF_API void smart2k_ff_query_caps(Smart2KFFmpegCaps *out_caps);
S2K_FF_API int smart2k_ff_open_video_decoder(
    const char *codec_name,
    int use_hardware,
    int max_threads,
    int enable_film_grain,
    int lowres,
    int source_w,
    int source_h,
    void **out_avctx,
    Smart2KDecoderStatus *out_status);
S2K_FF_API int smart2k_ff_verify_decoded_dims(
    const void *avframe,
    int source_w,
    int source_h,
    int requested_lowres,
    int using_hardware,
    Smart2KDecoderStatus *io_status);
S2K_FF_API void smart2k_ff_close_decoder(void **io_avctx);
S2K_FF_API const char *smart2k_ff_version_string(void);

#ifdef __cplusplus
}
#endif

#endif /* SMART2K_FFMPEG_BRIDGE_H */
