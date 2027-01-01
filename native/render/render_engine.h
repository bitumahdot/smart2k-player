#ifndef SMART2K_RENDER_ENGINE_H
#define SMART2K_RENDER_ENGINE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define S2K_RENDER_API __attribute__((visibility("default")))
#else
#  define S2K_RENDER_API
#endif

typedef enum {
    S2K_PIX_RGBA8 = 0,
    S2K_PIX_NV12 = 1,
    S2K_PIX_YUV420P = 2,
    S2K_PIX_P010 = 3,
    S2K_PIX_EXTERNAL_OES = 4
} Smart2KPixelFormat;

typedef enum {
    S2K_COLOR_SDR_BT709 = 0,
    S2K_COLOR_HDR10_PQ_BT2020 = 1,
    S2K_COLOR_HLG_BT2020 = 2
} Smart2KColorSpace;

typedef enum {
    S2K_RANGE_LIMITED = 0,
    S2K_RANGE_FULL = 1
} Smart2KColorRange;

/* SMPTE ST 2094-40 (HDR10+) dynamic metadata subset for per-scene tone mapping. */
typedef struct {
    int present;
    float maxscl[3];               /* Normalized or nits (0..10000) */
    float average_maxrgb;          /* Nits (0..10000) */
    int tone_mapping_flag;
    float knee_point_x;            /* 0..1 */
    float knee_point_y;            /* 0..1 */
    int num_bezier_anchors;        /* 0..15 */
    float bezier_anchors[15];      /* 0..1 */
} Smart2KHDR10PlusMeta;

typedef struct {
    float max_display_nits;        /* e.g. 1000.0 or 4000.0 */
    float min_display_nits;        /* e.g. 0.005 */
    float max_cll;                 /* Content Light Level */
    float max_fall;                /* Frame Average Light Level */
    float target_display_nits;     /* e.g. 400.0 - 600.0 for mobile OLED/LCD */
    Smart2KHDR10PlusMeta hdr10_plus;
} Smart2KHDRMetadata;

typedef struct {
    Smart2KPixelFormat format;
    Smart2KColorSpace colorspace;
    Smart2KColorRange range;
    int width;
    int height;
    /* Plane pointers/strides for CPU-uploaded frames (unused for EXTERNAL_OES). */
    const uint8_t *plane_data[3];
    int plane_stride[3];
    /* Optional external OES texture ID when format == S2K_PIX_EXTERNAL_OES. */
    uint32_t oes_texture_id;
    float tex_transform[16];       /* SurfaceTexture 4x4 transform matrix */
    Smart2KHDRMetadata hdr;
} Smart2KVideoFrame;

typedef struct {
    int output_w;                  /* Target render width (e.g. 2560) */
    int output_h;                  /* Target render height (e.g. 1440) */
    int surface_w;                 /* Actual window/surface width */
    int surface_h;                 /* Actual window/surface height */
    int enable_bicubic_downscale;  /* 1 for sharp 4K->2K GPU downscaling */
    int enable_hdr_tonemap;        /* 1 to tone map HDR10/HDR10+ to display */
    int ring_buffer_size;          /* 2 or 3 (clamped to 1..3) */
    const char *shader_cache_dir;  /* Optional directory for GL program binaries */
} Smart2KRenderConfig;

typedef struct {
    int gl_initialized;
    int gl_major;
    int gl_minor;
    int max_texture_size;
    int supports_rgba16f;
    int supports_program_binary;
    int supports_fence_sync;
    int supports_external_oes;
    uint32_t frames_rendered;
    uint32_t last_output_tex;
    int last_output_w;
    int last_output_h;
    char renderer_string[128];
} Smart2KRenderStats;

typedef struct Smart2KRenderContext Smart2KRenderContext;

S2K_RENDER_API Smart2KRenderContext *smart2k_render_create(const Smart2KRenderConfig *cfg);
S2K_RENDER_API int smart2k_render_init_gl(Smart2KRenderContext *ctx);
S2K_RENDER_API int smart2k_render_update_config(Smart2KRenderContext *ctx,
                                                const Smart2KRenderConfig *cfg);
/*
 * Renders a decoded frame into the internal ring-buffered RGBA texture (2K or target size),
 * applying YUV->RGB conversion, HDR10/HDR10+ tone mapping, and bicubic downscale if needed.
 * Returns 0 on success and outputs the produced GL texture ID for optional chaining into
 * libsmart2k_upscale.so OR direct presentation via smart2k_render_present().
 */
S2K_RENDER_API int smart2k_render_process_frame(Smart2KRenderContext *ctx,
                                                const Smart2KVideoFrame *frame,
                                                uint32_t *out_tex_id,
                                                int *out_w,
                                                int *out_h);
/* Draws any RGBA GL texture to the default framebuffer (0) preserving aspect ratio. */
S2K_RENDER_API int smart2k_render_present(Smart2KRenderContext *ctx,
                                          uint32_t tex_id,
                                          int src_w,
                                          int src_h,
                                          int surface_w,
                                          int surface_h);
S2K_RENDER_API void smart2k_render_get_stats(const Smart2KRenderContext *ctx,
                                             Smart2KRenderStats *out_stats);
S2K_RENDER_API void smart2k_render_destroy(Smart2KRenderContext *ctx);

/* Pure helper usable on host tests without an EGL context. */
S2K_RENDER_API void smart2k_render_compute_viewport(int src_w, int src_h,
                                                    int dst_w, int dst_h,
                                                    int *vp_x, int *vp_y,
                                                    int *vp_w, int *vp_h);

#ifdef __cplusplus
}
#endif

#endif /* SMART2K_RENDER_ENGINE_H */
