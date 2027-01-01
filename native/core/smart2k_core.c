#include "smart2k.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#define SMART2K_VERSION_STR "1.0.0-sd695"
#define AUTO_DOWNGRADE_HOLD_FRAMES 5
#define AUTO_UPGRADE_HOLD_FRAMES   15
#define AI_BUDGET_RATIO            0.85f

typedef struct {
    Smart2KSettings settings;
    int auto_in_smooth;
    int low_perf_streak;
    int high_perf_streak;
    int ai_backoff_frames;
    int ai_throttled;
} Smart2KRuntime;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static Smart2KRuntime g_runtime = {
    .settings = {
        .render_mode = RENDER_AUTO,
        .upscale_type = UPSCALE_HUMANS_CGI,
        .upscale_power = POWER_SMOOTH,
        .upscale_on = 0
    },
    .auto_in_smooth = 0,
    .low_perf_streak = 0,
    .high_perf_streak = 0,
    .ai_backoff_frames = 0,
    .ai_throttled = 0
};

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int make_even(int v) {
    if (v < 2) return 2;
    return v & ~1;
}

static int str_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

SMART2K_API const char *smart2k_version(void) {
    return SMART2K_VERSION_STR;
}

SMART2K_API const char *smart2k_codec_name(Smart2KCodec codec) {
    switch (codec) {
        case SMART2K_CODEC_H264: return "h264";
        case SMART2K_CODEC_HEVC: return "hevc";
        case SMART2K_CODEC_AV1:  return "av1";
        case SMART2K_CODEC_VP9:  return "vp9";
        case SMART2K_CODEC_VP8:  return "vp8";
        default:                 return "unknown";
    }
}

SMART2K_API const char *smart2k_render_mode_name(RenderMode mode) {
    switch (mode) {
        case RENDER_OFF:        return "OFF";
        case RENDER_SMOOTH_2K:  return "SMOOTH_2K";
        case RENDER_QUALITY_2K: return "QUALITY_2K";
        case RENDER_AUTO:       return "AUTO";
        default:                return "UNKNOWN";
    }
}

SMART2K_API Smart2KCodec smart2k_detect_codec(const char *name_or_mime) {
    if (!name_or_mime) return SMART2K_CODEC_UNKNOWN;
    if (str_contains_ci(name_or_mime, "av01") ||
        str_contains_ci(name_or_mime, "av1") ||
        str_contains_ci(name_or_mime, "dav1d")) {
        return SMART2K_CODEC_AV1;
    }
    if (str_contains_ci(name_or_mime, "hevc") ||
        str_contains_ci(name_or_mime, "h265") ||
        str_contains_ci(name_or_mime, "h.265") ||
        str_contains_ci(name_or_mime, "hev1") ||
        str_contains_ci(name_or_mime, "hvc1")) {
        return SMART2K_CODEC_HEVC;
    }
    if (str_contains_ci(name_or_mime, "h264") ||
        str_contains_ci(name_or_mime, "h.264") ||
        str_contains_ci(name_or_mime, "avc1") ||
        str_contains_ci(name_or_mime, "avc")) {
        return SMART2K_CODEC_H264;
    }
    if (str_contains_ci(name_or_mime, "vp9") ||
        str_contains_ci(name_or_mime, "vp09")) {
        return SMART2K_CODEC_VP9;
    }
    if (str_contains_ci(name_or_mime, "vp8") ||
        str_contains_ci(name_or_mime, "vp08")) {
        return SMART2K_CODEC_VP8;
    }
    return SMART2K_CODEC_UNKNOWN;
}

SMART2K_API Smart2KAudioCodec smart2k_detect_audio_codec(const char *name_or_mime) {
    if (!name_or_mime) return SMART2K_AUDIO_UNKNOWN;
    if (str_contains_ci(name_or_mime, "eac3") ||
        str_contains_ci(name_or_mime, "ec-3") ||
        str_contains_ci(name_or_mime, "e-ac-3") ||
        str_contains_ci(name_or_mime, "dolby digital plus")) {
        return SMART2K_AUDIO_EAC3;
    }
    if (str_contains_ci(name_or_mime, "truehd") ||
        str_contains_ci(name_or_mime, "true-hd") ||
        str_contains_ci(name_or_mime, "mlp")) {
        return SMART2K_AUDIO_TRUEHD;
    }
    return SMART2K_AUDIO_UNKNOWN;
}

SMART2K_API int smart2k_compute_output_size(int src_w, int src_h,
                                            int max_w, int max_h,
                                            int allow_upscale,
                                            int *out_w, int *out_h) {
    if (src_w <= 0 || src_h <= 0 || max_w <= 0 || max_h <= 0 || !out_w || !out_h) {
        return -1;
    }

    /* Handle portrait or landscape consistently without stretching. */
    int box_w = max_w;
    int box_h = max_h;
    if (src_h > src_w && max_w > max_h) {
        box_w = max_h;
        box_h = max_w;
    }

    double sx = (double)box_w / (double)src_w;
    double sy = (double)box_h / (double)src_h;
    double scale = (sx < sy) ? sx : sy;

    if (!allow_upscale && scale > 1.0) {
        scale = 1.0;
    }

    int rw = make_even((int)(src_w * scale + 0.5));
    int rh = make_even((int)(src_h * scale + 0.5));

    if (rw > box_w) rw = make_even(box_w);
    if (rh > box_h) rh = make_even(box_h);

    *out_w = rw;
    *out_h = rh;
    return 0;
}

SMART2K_API void smart2k_set_settings(const Smart2KSettings *settings) {
    if (!settings) return;
    pthread_mutex_lock(&g_lock);
    if (settings->render_mode >= RENDER_OFF && settings->render_mode <= RENDER_AUTO) {
        g_runtime.settings.render_mode = settings->render_mode;
    }
    if (settings->upscale_type == UPSCALE_HUMANS_CGI ||
        settings->upscale_type == UPSCALE_ANIMATION) {
        g_runtime.settings.upscale_type = settings->upscale_type;
    }
    if (settings->upscale_power >= POWER_SMOOTH &&
        settings->upscale_power <= POWER_ULTRAFORCE) {
        g_runtime.settings.upscale_power = settings->upscale_power;
    }
    g_runtime.settings.upscale_on = settings->upscale_on ? 1 : 0;
    if (!g_runtime.settings.upscale_on) {
        g_runtime.ai_throttled = 0;
        g_runtime.ai_backoff_frames = 0;
    }
    pthread_mutex_unlock(&g_lock);
}

SMART2K_API void smart2k_get_settings(Smart2KSettings *out_settings) {
    if (!out_settings) return;
    pthread_mutex_lock(&g_lock);
    *out_settings = g_runtime.settings;
    pthread_mutex_unlock(&g_lock);
}

SMART2K_API void smart2k_reset_runtime(void) {
    pthread_mutex_lock(&g_lock);
    g_runtime.auto_in_smooth = 0;
    g_runtime.low_perf_streak = 0;
    g_runtime.high_perf_streak = 0;
    g_runtime.ai_backoff_frames = 0;
    g_runtime.ai_throttled = 0;
    pthread_mutex_unlock(&g_lock);
}

static RenderMode resolve_auto_mode_locked(float current_fps, float target_fps, int thermal_state) {
    float fps_floor = (target_fps > 0.0f) ? (target_fps * 0.85f) : 24.0f;
    float fps_recover = (target_fps > 0.0f) ? (target_fps * 0.96f) : 28.5f;

    int fps_known = (current_fps > 0.1f);
    int under_pressure = (thermal_state >= SMART2K_THERMAL_MODERATE) ||
                         (fps_known && current_fps < fps_floor);
    int healthy = (thermal_state <= SMART2K_THERMAL_LIGHT) &&
                  (!fps_known || current_fps >= fps_recover);

    if (thermal_state >= SMART2K_THERMAL_SEVERE) {
        g_runtime.auto_in_smooth = 1;
        g_runtime.low_perf_streak = AUTO_DOWNGRADE_HOLD_FRAMES;
        g_runtime.high_perf_streak = 0;
    } else if (under_pressure) {
        g_runtime.low_perf_streak++;
        g_runtime.high_perf_streak = 0;
        if (g_runtime.low_perf_streak >= AUTO_DOWNGRADE_HOLD_FRAMES) {
            g_runtime.auto_in_smooth = 1;
        }
    } else if (healthy) {
        g_runtime.high_perf_streak++;
        g_runtime.low_perf_streak = 0;
        if (g_runtime.high_perf_streak >= AUTO_UPGRADE_HOLD_FRAMES) {
            g_runtime.auto_in_smooth = 0;
        }
    }

    return g_runtime.auto_in_smooth ? RENDER_SMOOTH_2K : RENDER_QUALITY_2K;
}

SMART2K_API Smart2KConfig smart2k_optimize_ex(const Smart2KVideoInfo *video,
                                              const Smart2KTelemetry *telemetry,
                                              Smart2KDiagnostics *out_diag) {
    Smart2KConfig cfg;
    memset(&cfg, 0, sizeof(cfg));

    Smart2KDiagnostics diag;
    memset(&diag, 0, sizeof(diag));

    int codec = video ? (int)video->codec : (int)SMART2K_CODEC_UNKNOWN;
    int width = video ? video->width : 0;
    int height = video ? video->height : 0;
    float target_fps = (video && video->source_fps > 1.0f) ? video->source_fps : 30.0f;

    float current_fps = telemetry ? telemetry->current_fps : 0.0f;
    float telemetry_target_fps = (telemetry && telemetry->target_fps > 1.0f)
                                     ? telemetry->target_fps : target_fps;
    int thermal_state = telemetry ? telemetry->thermal_state : SMART2K_THERMAL_NONE;
    float ai_frame_ms = telemetry ? telemetry->ai_frame_ms : 0.0f;
    int max_cores = (telemetry && telemetry->available_cpu_cores > 0)
                        ? telemetry->available_cpu_cores : SMART2K_MAX_DAV1D_THREADS;

    /* Classify resolution band by longer/shorter edge so ultrawide/portrait classify accurately. */
    int long_edge = (width >= height) ? width : height;
    int short_edge = (width >= height) ? height : width;

    int is_4k = (long_edge >= 3200 || short_edge >= 1800);
    int is_1440p = (!is_4k && (long_edge >= 2300 || short_edge >= 1300));
    int is_1080p = (!is_4k && !is_1440p && (long_edge >= 1600 || short_edge >= 900));
    int is_720p = (!is_4k && !is_1440p && !is_1080p && (long_edge >= 1100 || short_edge >= 650));

    diag.is_4k = is_4k;
    diag.is_1440p = is_1440p;
    diag.is_1080p = is_1080p;
    diag.is_720p = is_720p;

    pthread_mutex_lock(&g_lock);
    Smart2KSettings s = g_runtime.settings;

    RenderMode effective_mode = s.render_mode;
    if (s.render_mode == RENDER_AUTO) {
        effective_mode = resolve_auto_mode_locked(current_fps, telemetry_target_fps, thermal_state);
    }
    diag.effective_render_mode = effective_mode;

    /* Hardware decoding policy for Snapdragon 695 (no HW AV1 decoder on SD695). */
    if (codec == SMART2K_CODEC_AV1) {
        cfg.use_hardware = 0;
        cfg.threads = clamp_int(max_cores, 1, SMART2K_MAX_DAV1D_THREADS);
        cfg.film_grain = 0; /* Disable film grain synthesis by default to save CPU. */
    } else if (codec == SMART2K_CODEC_H264 || codec == SMART2K_CODEC_HEVC ||
               codec == SMART2K_CODEC_VP9 || codec == SMART2K_CODEC_VP8) {
        cfg.use_hardware = 1;
        cfg.threads = 0; /* MediaCodec manages its own threads. */
        cfg.film_grain = 0;
    } else {
        cfg.use_hardware = 0;
        cfg.threads = clamp_int(max_cores, 1, 4);
        cfg.film_grain = 0;
    }

    /*
     * Resolution rules (Section 9 & 10):
     * - 144p..480p: original rendering
     * - 720p: original rendering unless Upscale is enabled
     * - 1080p: allow 1.5K or 2K output
     * - 2560x1440: native 2K rendering
     * - 3840x2160: 2K output
     */
    int out_w = (width > 0) ? make_even(width) : 0;
    int out_h = (height > 0) ? make_even(height) : 0;

    if (width > 0 && height > 0) {
        if (effective_mode == RENDER_OFF) {
            out_w = make_even(width);
            out_h = make_even(height);
        } else if (is_4k) {
            smart2k_compute_output_size(width, height,
                                        SMART2K_TARGET_2K_W, SMART2K_TARGET_2K_H,
                                        0, &out_w, &out_h);
        } else if (is_1440p) {
            smart2k_compute_output_size(width, height,
                                        SMART2K_TARGET_2K_W, SMART2K_TARGET_2K_H,
                                        1, &out_w, &out_h);
        } else if (is_1080p) {
            if (effective_mode == RENDER_SMOOTH_2K && !s.upscale_on) {
                /* Keep lightweight 1080p/native when Smooth 2K and upscale disabled. */
                out_w = make_even(width);
                out_h = make_even(height);
            } else {
                smart2k_compute_output_size(width, height,
                                            SMART2K_TARGET_2K_W, SMART2K_TARGET_2K_H,
                                            1, &out_w, &out_h);
            }
        } else if (is_720p) {
            if (s.upscale_on) {
                /* 1.5K in Smooth, 2K in Quality */
                int max_w = (effective_mode == RENDER_SMOOTH_2K) ? 1920 : SMART2K_TARGET_2K_W;
                int max_h = (effective_mode == RENDER_SMOOTH_2K) ? 1080 : SMART2K_TARGET_2K_H;
                smart2k_compute_output_size(width, height, max_w, max_h, 1, &out_w, &out_h);
            } else {
                out_w = make_even(width);
                out_h = make_even(height);
            }
        } else {
            /* 144p - 480p: keep original resolution. */
            out_w = make_even(width);
            out_h = make_even(height);
        }
        diag.aspect_preserved = 1;
    }

    cfg.render_w = out_w;
    cfg.render_h = out_h;

    /*
     * lowres policy:
     * Never assume FFmpeg lowres=1 works with Android MediaCodec hardware decoding.
     * Only request lowres=1 for software decoding on 4K inputs in Smooth 2K mode.
     */
    if (is_4k && effective_mode == RENDER_SMOOTH_2K) {
        if (!cfg.use_hardware) {
            cfg.lowres = (codec == SMART2K_CODEC_AV1) ? 0 : 1;
            if (codec == SMART2K_CODEC_AV1) {
                /* libdav1d does not use FFmpeg's lowres=1 IDCT shortcut; verify real frame dims. */
                diag.lowres_hw_caveat = 1;
            }
        } else {
            cfg.lowres = 0;
            diag.lowres_hw_caveat = 1;
        }
    } else {
        cfg.lowres = 0;
    }

    /* Upscale configuration (Anime4K, CAS, TFLite strictly independent). */
    cfg.use_anime4k = 0;
    cfg.use_cas = 0;
    cfg.use_tflite = 0;
    diag.anime4k_profile = 0;
    diag.cas_sharpness = 0.0f;

    /* AI rules: strictly allowed ONLY on 720p and 1080p, NEVER on 4K or <=480p. */
    int ai_allowed = (is_720p || is_1080p) && !is_4k && !is_1440p;
    diag.ai_allowed_by_resolution = ai_allowed;

    float frame_budget_ms = (telemetry_target_fps > 1.0f) ? (1000.0f / telemetry_target_fps) : 33.3f;
    if (ai_frame_ms > frame_budget_ms * AI_BUDGET_RATIO ||
        thermal_state >= SMART2K_THERMAL_SEVERE ||
        (current_fps > 0.1f && current_fps < telemetry_target_fps * 0.78f)) {
        g_runtime.ai_throttled = 1;
        g_runtime.ai_backoff_frames = 30;
    } else if (g_runtime.ai_backoff_frames > 0) {
        g_runtime.ai_backoff_frames--;
        if (g_runtime.ai_backoff_frames == 0 && thermal_state <= SMART2K_THERMAL_LIGHT) {
            g_runtime.ai_throttled = 0;
        }
    }
    diag.ai_throttled = g_runtime.ai_throttled;

    if (s.upscale_on) {
        int is_anime = (s.upscale_type == UPSCALE_ANIMATION);
        switch (s.upscale_power) {
            case POWER_SMOOTH:
                cfg.use_cas = 1;
                diag.cas_sharpness = is_anime ? 0.35f : 0.25f;
                break;

            case POWER_FAST:
                if (is_anime) {
                    cfg.use_anime4k = 1;
                    diag.anime4k_profile = 1;
                } else {
                    cfg.use_cas = 1;
                    diag.cas_sharpness = 0.35f;
                }
                break;

            case POWER_STABLE:
                if (is_anime) {
                    cfg.use_anime4k = 1;
                    diag.anime4k_profile = 2;
                } else {
                    cfg.use_cas = 1;
                    diag.cas_sharpness = 0.45f;
                }
                break;

            case POWER_HIGH:
                cfg.use_cas = 1;
                diag.cas_sharpness = is_anime ? 0.40f : 0.55f;
                if (is_anime) {
                    cfg.use_anime4k = 1;
                    diag.anime4k_profile = 2;
                }
                break;

            case POWER_EXTREME:
                if (ai_allowed && !g_runtime.ai_throttled) {
                    cfg.use_tflite = 1;
                } else {
                    /* Graceful fallback keeps playback running smoothly. */
                    if (is_anime) {
                        cfg.use_anime4k = 1;
                        diag.anime4k_profile = 1;
                    } else {
                        cfg.use_cas = 1;
                        diag.cas_sharpness = 0.45f;
                    }
                }
                break;

            case POWER_ULTRAFORCE:
                cfg.use_cas = 1;
                diag.cas_sharpness = is_anime ? 0.40f : 0.55f;
                if (is_anime) {
                    cfg.use_anime4k = 1;
                    diag.anime4k_profile = 2;
                }
                if (ai_allowed && !g_runtime.ai_throttled) {
                    cfg.use_tflite = 1;
                }
                break;

            default:
                break;
        }
    }

    /* Thermal safeguard: cut Anime4K profile down under critical heat. */
    if (thermal_state >= SMART2K_THERMAL_CRITICAL) {
        cfg.use_tflite = 0;
        if (diag.anime4k_profile > 1) diag.anime4k_profile = 1;
        diag.ai_throttled = 1;
    }

    snprintf(diag.reason, sizeof(diag.reason),
             "codec=%s %dx%d->%dx%d mode=%s hw=%d thr=%d lowres=%d a4k=%d(p%d) cas=%d tfl=%d",
             smart2k_codec_name((Smart2KCodec)codec),
             width, height, cfg.render_w, cfg.render_h,
             smart2k_render_mode_name(effective_mode),
             cfg.use_hardware, cfg.threads, cfg.lowres,
             cfg.use_anime4k, diag.anime4k_profile,
             cfg.use_cas, cfg.use_tflite);

    pthread_mutex_unlock(&g_lock);

    if (out_diag) {
        *out_diag = diag;
    }
    return cfg;
}

SMART2K_API Smart2KConfig smart2k_optimize(int codec, int width, int height,
                                           float current_fps, int thermal_state) {
    Smart2KVideoInfo video;
    memset(&video, 0, sizeof(video));
    video.codec = (Smart2KCodec)codec;
    video.width = width;
    video.height = height;
    video.source_fps = 30.0f;

    Smart2KTelemetry tel;
    memset(&tel, 0, sizeof(tel));
    tel.current_fps = current_fps;
    tel.target_fps = 30.0f;
    tel.thermal_state = thermal_state;
    tel.available_cpu_cores = SMART2K_MAX_DAV1D_THREADS;

    return smart2k_optimize_ex(&video, &tel, NULL);
}
