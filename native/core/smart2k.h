#ifndef SMART2K_H
#define SMART2K_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#  define SMART2K_API __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#  define SMART2K_API __attribute__((visibility("default")))
#else
#  define SMART2K_API
#endif

#define SMART2K_TARGET_2K_W 2560
#define SMART2K_TARGET_2K_H 1440
#define SMART2K_MAX_DAV1D_THREADS 8

typedef enum {
    RENDER_OFF = 0,
    RENDER_SMOOTH_2K = 1,
    RENDER_QUALITY_2K = 2,
    RENDER_AUTO = 3
} RenderMode;

typedef enum {
    UPSCALE_HUMANS_CGI = 0,
    UPSCALE_ANIMATION = 1
} UpscaleType;

typedef enum {
    POWER_SMOOTH = 0,
    POWER_FAST = 1,
    POWER_STABLE = 2,
    POWER_HIGH = 3,
    POWER_EXTREME = 4,
    POWER_ULTRAFORCE = 5
} UpscalePower;

typedef enum {
    SMART2K_CODEC_UNKNOWN = 0,
    SMART2K_CODEC_H264 = 1,
    SMART2K_CODEC_HEVC = 2,
    SMART2K_CODEC_AV1 = 3,
    SMART2K_CODEC_VP9 = 4,
    SMART2K_CODEC_VP8 = 5
} Smart2KCodec;

typedef enum {
    SMART2K_AUDIO_UNKNOWN = 0,
    SMART2K_AUDIO_EAC3 = 1,
    SMART2K_AUDIO_TRUEHD = 2
} Smart2KAudioCodec;

/* Mirrors Android PowerManager.THERMAL_STATUS_* values. */
typedef enum {
    SMART2K_THERMAL_NONE = 0,
    SMART2K_THERMAL_LIGHT = 1,
    SMART2K_THERMAL_MODERATE = 2,
    SMART2K_THERMAL_SEVERE = 3,
    SMART2K_THERMAL_CRITICAL = 4
} Smart2KThermalState;

typedef struct {
    RenderMode render_mode;
    UpscaleType upscale_type;
    UpscalePower upscale_power;
    int upscale_on;
} Smart2KSettings;

typedef struct {
    int lowres;
    int render_w;
    int render_h;
    int use_hardware;
    int threads;
    int film_grain;
    int use_anime4k;
    int use_cas;
    int use_tflite;
} Smart2KConfig;

typedef struct {
    Smart2KCodec codec;
    int width;
    int height;
    int is_10bit;
    int is_hdr;
    int has_hdr10_plus;
    float source_fps;
} Smart2KVideoInfo;

typedef struct {
    float current_fps;
    float target_fps;
    int thermal_state;
    float ai_frame_ms;
    int available_cpu_cores;
} Smart2KTelemetry;

typedef struct {
    RenderMode effective_render_mode;
    int ai_allowed_by_resolution;
    int ai_throttled;
    int lowres_hw_caveat;
    int aspect_preserved;
    int is_4k;
    int is_1440p;
    int is_1080p;
    int is_720p;
    int anime4k_profile; /* 0=off, 1=fast (S/M), 2=stable (full CNN_M/S chain) */
    float cas_sharpness; /* 0.0 - 1.0 */
    char reason[192];
} Smart2KDiagnostics;

/* Existing core API */
SMART2K_API void smart2k_set_settings(const Smart2KSettings *settings);
SMART2K_API Smart2KConfig smart2k_optimize(int codec, int width, int height,
                                           float current_fps, int thermal_state);

/* Extended control & diagnostics API (independent of Android UI) */
SMART2K_API void smart2k_get_settings(Smart2KSettings *out_settings);
SMART2K_API void smart2k_reset_runtime(void);
SMART2K_API Smart2KConfig smart2k_optimize_ex(const Smart2KVideoInfo *video,
                                              const Smart2KTelemetry *telemetry,
                                              Smart2KDiagnostics *out_diag);
SMART2K_API Smart2KCodec smart2k_detect_codec(const char *name_or_mime);
SMART2K_API Smart2KAudioCodec smart2k_detect_audio_codec(const char *name_or_mime);
SMART2K_API int smart2k_compute_output_size(int src_w, int src_h,
                                            int max_w, int max_h,
                                            int allow_upscale,
                                            int *out_w, int *out_h);
SMART2K_API const char *smart2k_codec_name(Smart2KCodec codec);
SMART2K_API const char *smart2k_render_mode_name(RenderMode mode);
SMART2K_API const char *smart2k_version(void);

#ifdef __cplusplus
}
#endif

#endif /* SMART2K_H */
