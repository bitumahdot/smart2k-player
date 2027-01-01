#ifndef SMART2K_UPSCALE_ENGINE_H
#define SMART2K_UPSCALE_ENGINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define S2K_UP_API __attribute__((visibility("default")))
#else
#  define S2K_UP_API
#endif

/*
 * Smart2KUpscaleParams mirrors the enhancement fields decided by libsmart2k_core.so,
 * keeping libsmart2k_upscale.so independently buildable and linkable (no core dependency required).
 */
typedef struct {
    int upscale_on;           /* 0 = completely dormant (zero shaders/model/delegate init) */
    int use_anime4k;          /* Kept strictly named use_anime4k */
    int anime4k_profile;      /* 0=OFF, 1=FAST (CNN_S), 2=STABLE_MODE_A, 3=MODE_C_DENOISE */
    int anime4k_denoise;      /* 1 to include upstream Anime4K_Denoise_Bilateral_Mean.glsl */
    int use_cas;              /* Separate AMD FidelityFX CAS toggle */
    float cas_sharpness;      /* 0.0 .. 1.0 */
    int use_tflite;           /* Optional LiteRT/TFLite AI enhancement (720p/1080p only) */
    const char *model_path;   /* Path to real .tflite model (NULL if unavailable) */
    const char *cache_dir;    /* Optional GPU delegate serialization dir */
    float ai_frame_budget_ms; /* Auto-disable threshold (e.g. 28.0f for 30fps) */
} Smart2KUpscaleParams;

typedef struct {
    int anime4k_initialized;
    int cas_initialized;
    int tflite_initialized;
    int tflite_using_gpu;
    int tflite_auto_disabled;
    int tflite_status;        /* Matches smart2k::tflite_ai::Status */
    float last_ai_ms;
    char anime4k_commit[48];
    char last_error[256];
} Smart2KUpscaleStatus;

typedef struct Smart2KUpscaleContext Smart2KUpscaleContext;

S2K_UP_API Smart2KUpscaleContext *smart2k_upscale_create(void);
/* Applies params lazily: initializes ONLY enabled modules, releases disabled ones. */
S2K_UP_API int smart2k_upscale_configure(Smart2KUpscaleContext *ctx,
                                         const Smart2KUpscaleParams *params);
/*
 * GLES texture processing path (Anime4K + CAS).
 * When upscale_on == 0, passes input_tex straight through without allocating GL resources.
 */
S2K_UP_API uint32_t smart2k_upscale_process_gl(Smart2KUpscaleContext *ctx,
                                               uint32_t input_tex,
                                               int in_w, int in_h,
                                               int out_w, int out_h);
/*
 * Optional CPU/GPU-delegate tiled TFLite RGBA enhancement (256x256 overlap tiles).
 * Strictly rejects 4K and <=480p frames.
 */
S2K_UP_API int smart2k_upscale_process_ai_rgba(Smart2KUpscaleContext *ctx,
                                               const uint8_t *src_rgba,
                                               int src_w, int src_h,
                                               uint8_t *dst_rgba,
                                               int dst_w, int dst_h,
                                               int *out_actual_w,
                                               int *out_actual_h);
S2K_UP_API void smart2k_upscale_get_status(const Smart2KUpscaleContext *ctx,
                                           Smart2KUpscaleStatus *out_status);
S2K_UP_API const char *smart2k_upscale_anime4k_commit(void);
S2K_UP_API void smart2k_upscale_destroy(Smart2KUpscaleContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* SMART2K_UPSCALE_ENGINE_H */
