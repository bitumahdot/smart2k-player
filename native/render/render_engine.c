#include "render_engine.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
#  include <android/log.h>
#  define RLOGI(...) __android_log_print(ANDROID_LOG_INFO,  "Smart2KRender", __VA_ARGS__)
#  define RLOGW(...) __android_log_print(ANDROID_LOG_WARN,  "Smart2KRender", __VA_ARGS__)
#  define RLOGE(...) __android_log_print(ANDROID_LOG_ERROR, "Smart2KRender", __VA_ARGS__)
#else
#  define RLOGI(...) do { fprintf(stdout, "[Smart2KRender] " __VA_ARGS__); fputc('\n', stdout); } while (0)
#  define RLOGW(...) do { fprintf(stderr, "[Smart2KRender WARN] " __VA_ARGS__); fputc('\n', stderr); } while (0)
#  define RLOGE(...) do { fprintf(stderr, "[Smart2KRender ERR] " __VA_ARGS__); fputc('\n', stderr); } while (0)
#endif

/* Generated at build time from native/render/shaders (.vert and .frag files) */
#include "render_shaders_embedded.h"

#ifndef GL_R16_EXT
#define GL_R16_EXT  0x822A
#endif
#ifndef GL_RG16_EXT
#define GL_RG16_EXT 0x822C
#endif
#ifndef GL_HALF_FLOAT_OES
#define GL_HALF_FLOAT_OES 0x8D61
#endif

#define MAX_RING_BUFFERS 3

typedef struct {
    GLuint fbo;
    GLuint tex;
    int w;
    int h;
    GLenum internal_fmt;
    GLsync fence;
} RenderTarget;

struct Smart2KRenderContext {
    Smart2KRenderConfig cfg;
    Smart2KRenderStats stats;

    GLuint vao;
    GLuint prog_yuv;
    GLuint prog_oes;
    GLuint prog_tonemap;
    GLuint prog_downscale;
    GLuint prog_present;

    /* Input plane textures */
    GLuint plane_tex[3];
    int plane_w[3];
    int plane_h[3];
    GLenum plane_fmt[3];

    /* Staging + ring-buffered output targets */
    RenderTarget stage_a;       /* YUV/OES -> RGBA */
    RenderTarget stage_b;       /* HDR tone-map stage */
    RenderTarget ring[MAX_RING_BUFFERS];
    int ring_count;
    int ring_index;

    int supports_norm16;
    char cache_dir[512];
};

static const float kIdentityMat4[16] = {
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f
};

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int has_gl_extension(const char *ext_name) {
    GLint num = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &num);
    for (GLint i = 0; i < num; ++i) {
        const char *ext = (const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i);
        if (ext && strcmp(ext, ext_name) == 0) return 1;
    }
    return 0;
}

static uint32_t fnv1a_hash(const char *a, const char *b) {
    uint32_t h = 2166136261u;
    if (a) {
        for (const unsigned char *p = (const unsigned char *)a; *p; ++p) {
            h ^= *p;
            h *= 16777619u;
        }
    }
    if (b) {
        for (const unsigned char *p = (const unsigned char *)b; *p; ++p) {
            h ^= *p;
            h *= 16777619u;
        }
    }
    return h;
}

static GLuint compile_shader(GLenum type, const char *src, const char *label) {
    GLuint s = glCreateShader(type);
    if (!s) return 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, (GLsizei)sizeof(log), NULL, log);
        RLOGE("Shader compile failed (%s): %s", label ? label : "?", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint try_load_cached_program(const Smart2KRenderContext *ctx,
                                      uint32_t key,
                                      const char *label) {
    if (!ctx->stats.supports_program_binary || !ctx->cache_dir[0]) return 0;
    char path[640];
    snprintf(path, sizeof(path), "%s/s2k_prog_%08x.bin", ctx->cache_dir, key);
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;

    GLenum bin_fmt = 0;
    uint32_t bin_len = 0;
    if (fread(&bin_fmt, sizeof(bin_fmt), 1, fp) != 1 ||
        fread(&bin_len, sizeof(bin_len), 1, fp) != 1 ||
        bin_len == 0 || bin_len > (8u * 1024u * 1024u)) {
        fclose(fp);
        return 0;
    }

    void *buf = malloc(bin_len);
    if (!buf) {
        fclose(fp);
        return 0;
    }
    size_t got = fread(buf, 1, bin_len, fp);
    fclose(fp);
    if (got != bin_len) {
        free(buf);
        return 0;
    }

    GLuint prog = glCreateProgram();
    glProgramBinary(prog, bin_fmt, buf, (GLsizei)bin_len);
    free(buf);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        RLOGW("Cached program invalid for %s, recompiling", label);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static void save_cached_program(const Smart2KRenderContext *ctx,
                                uint32_t key,
                                GLuint prog) {
    if (!ctx->stats.supports_program_binary || !ctx->cache_dir[0] || !prog) return;
    GLint bin_len = 0;
    glGetProgramiv(prog, GL_PROGRAM_BINARY_LENGTH, &bin_len);
    if (bin_len <= 0 || bin_len > (8 * 1024 * 1024)) return;

    void *buf = malloc((size_t)bin_len);
    if (!buf) return;
    GLenum bin_fmt = 0;
    GLsizei written = 0;
    glGetProgramBinary(prog, bin_len, &written, &bin_fmt, buf);
    if (written <= 0) {
        free(buf);
        return;
    }

    char path[640];
    snprintf(path, sizeof(path), "%s/s2k_prog_%08x.bin", ctx->cache_dir, key);
    FILE *fp = fopen(path, "wb");
    if (fp) {
        uint32_t len_u32 = (uint32_t)written;
        fwrite(&bin_fmt, sizeof(bin_fmt), 1, fp);
        fwrite(&len_u32, sizeof(len_u32), 1, fp);
        fwrite(buf, 1, (size_t)written, fp);
        fclose(fp);
    }
    free(buf);
}

static GLuint build_program(const Smart2KRenderContext *ctx,
                            const char *vs_src,
                            const char *fs_src,
                            const char *label) {
    uint32_t key = fnv1a_hash(vs_src, fs_src);
    GLuint cached = try_load_cached_program(ctx, key, label);
    if (cached) return cached;

    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src, label);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src, label);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    if (ctx->stats.supports_program_binary) {
        glProgramParameteri(prog, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    }
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, (GLsizei)sizeof(log), NULL, log);
        RLOGE("Program link failed (%s): %s", label ? label : "?", log);
        glDeleteProgram(prog);
        return 0;
    }

    save_cached_program(ctx, key, prog);
    return prog;
}

static void destroy_target(RenderTarget *rt) {
    if (!rt) return;
    if (rt->fence) {
        glDeleteSync(rt->fence);
        rt->fence = NULL;
    }
    if (rt->fbo) {
        glDeleteFramebuffers(1, &rt->fbo);
        rt->fbo = 0;
    }
    if (rt->tex) {
        glDeleteTextures(1, &rt->tex);
        rt->tex = 0;
    }
    rt->w = 0;
    rt->h = 0;
    rt->internal_fmt = 0;
}

static int ensure_target(RenderTarget *rt, int w, int h, int use_fp16) {
    GLenum ifmt = use_fp16 ? GL_RGBA16F : GL_RGBA8;
    if (rt->fbo && rt->tex && rt->w == w && rt->h == h && rt->internal_fmt == ifmt) {
        return 0;
    }
    destroy_target(rt);

    glGenTextures(1, &rt->tex);
    glBindTexture(GL_TEXTURE_2D, rt->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)ifmt, w, h, 0, GL_RGBA,
                 use_fp16 ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, NULL);

    glGenFramebuffers(1, &rt->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt->tex, 0);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        RLOGE("Framebuffer incomplete (0x%x) for %dx%d fp16=%d", status, w, h, use_fp16);
        destroy_target(rt);
        return -1;
    }
    rt->w = w;
    rt->h = h;
    rt->internal_fmt = ifmt;
    return 0;
}

static void upload_plane(GLuint tex, int w, int h, int stride_bytes,
                         const uint8_t *data, GLenum internal_fmt,
                         GLenum format, GLenum type, int bytes_per_pixel) {
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, (bytes_per_pixel >= 2) ? 2 : 1);

    int row_pixels = (stride_bytes > 0 && bytes_per_pixel > 0)
                         ? (stride_bytes / bytes_per_pixel) : 0;
    if (row_pixels > 0 && row_pixels != w) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, row_pixels);
    } else {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal_fmt, w, h, 0, format, type, data);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

static void set_identity_matrix(GLuint prog) {
    GLint loc = glGetUniformLocation(prog, "uTexMatrix");
    if (loc >= 0) {
        glUniformMatrix4fv(loc, 1, GL_FALSE, kIdentityMat4);
    }
}

S2K_RENDER_API void smart2k_render_compute_viewport(int src_w, int src_h,
                                                    int dst_w, int dst_h,
                                                    int *vp_x, int *vp_y,
                                                    int *vp_w, int *vp_h) {
    if (!vp_x || !vp_y || !vp_w || !vp_h) return;
    if (src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) {
        *vp_x = 0; *vp_y = 0; *vp_w = dst_w > 0 ? dst_w : 0; *vp_h = dst_h > 0 ? dst_h : 0;
        return;
    }
    double src_ar = (double)src_w / (double)src_h;
    double dst_ar = (double)dst_w / (double)dst_h;
    if (src_ar > dst_ar) {
        int w = dst_w;
        int h = (int)((double)dst_w / src_ar + 0.5);
        *vp_x = 0;
        *vp_y = (dst_h - h) / 2;
        *vp_w = w;
        *vp_h = h;
    } else {
        int h = dst_h;
        int w = (int)((double)dst_h * src_ar + 0.5);
        *vp_x = (dst_w - w) / 2;
        *vp_y = 0;
        *vp_w = w;
        *vp_h = h;
    }
}

S2K_RENDER_API Smart2KRenderContext *smart2k_render_create(const Smart2KRenderConfig *cfg) {
    Smart2KRenderContext *ctx = (Smart2KRenderContext *)calloc(1, sizeof(*ctx));
    if (!ctx) return NULL;
    if (cfg) {
        ctx->cfg = *cfg;
    } else {
        ctx->cfg.output_w = 2560;
        ctx->cfg.output_h = 1440;
        ctx->cfg.enable_bicubic_downscale = 1;
        ctx->cfg.enable_hdr_tonemap = 1;
        ctx->cfg.ring_buffer_size = 3;
    }
    ctx->ring_count = clamp_int(ctx->cfg.ring_buffer_size > 0 ? ctx->cfg.ring_buffer_size : 3,
                                1, MAX_RING_BUFFERS);
    if (cfg && cfg->shader_cache_dir && cfg->shader_cache_dir[0]) {
        snprintf(ctx->cache_dir, sizeof(ctx->cache_dir), "%s", cfg->shader_cache_dir);
    }
    return ctx;
}

S2K_RENDER_API int smart2k_render_init_gl(Smart2KRenderContext *ctx) {
    if (!ctx) return -1;
    if (ctx->stats.gl_initialized) return 0;

    const char *renderer = (const char *)glGetString(GL_RENDERER);
    if (!renderer) {
        RLOGE("No active EGL/OpenGL ES context.");
        return -1;
    }
    snprintf(ctx->stats.renderer_string, sizeof(ctx->stats.renderer_string), "%s", renderer);

    glGetIntegerv(GL_MAJOR_VERSION, &ctx->stats.gl_major);
    glGetIntegerv(GL_MINOR_VERSION, &ctx->stats.gl_minor);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &ctx->stats.max_texture_size);

    GLint num_bin_fmts = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &num_bin_fmts);
    ctx->stats.supports_program_binary = (num_bin_fmts > 0);
    ctx->stats.supports_rgba16f = has_gl_extension("GL_EXT_color_buffer_float") ||
                                  has_gl_extension("GL_EXT_color_buffer_half_float") ||
                                  (ctx->stats.gl_major >= 3 && ctx->stats.gl_minor >= 2);
    ctx->stats.supports_external_oes = has_gl_extension("GL_OES_EGL_image_external_essl3");
    ctx->stats.supports_fence_sync = (ctx->stats.gl_major >= 3);
    ctx->supports_norm16 = has_gl_extension("GL_EXT_texture_norm16");

    glGenVertexArrays(1, &ctx->vao);
    glGenTextures(3, ctx->plane_tex);

    ctx->prog_yuv = build_program(ctx, kS2KVertexShader, kS2KYuvToRgbFrag, "yuv_to_rgb");
    ctx->prog_tonemap = build_program(ctx, kS2KVertexShader, kS2KHdrTonemapFrag, "hdr10_tonemap");
    ctx->prog_downscale = build_program(ctx, kS2KVertexShader, kS2KDownscaleBicubicFrag, "downscale_bicubic");
    ctx->prog_present = ctx->prog_yuv; /* PixelFormat=0 acts as passthrough RGBA present. */

    if (ctx->stats.supports_external_oes) {
        ctx->prog_oes = build_program(ctx, kS2KVertexShader, kS2KOesExternalFrag, "oes_external");
    }

    if (!ctx->prog_yuv || !ctx->prog_tonemap || !ctx->prog_downscale) {
        RLOGE("Failed to build core GLES render shaders.");
        return -1;
    }

    ctx->stats.gl_initialized = 1;
    RLOGI("Initialized GLES %d.%d on %s (maxTex=%d fp16=%d norm16=%d oes=%d binCache=%d)",
          ctx->stats.gl_major, ctx->stats.gl_minor, ctx->stats.renderer_string,
          ctx->stats.max_texture_size, ctx->stats.supports_rgba16f,
          ctx->supports_norm16, ctx->stats.supports_external_oes,
          ctx->stats.supports_program_binary);
    return 0;
}

S2K_RENDER_API int smart2k_render_update_config(Smart2KRenderContext *ctx,
                                                const Smart2KRenderConfig *cfg) {
    if (!ctx || !cfg) return -1;
    ctx->cfg = *cfg;
    ctx->ring_count = clamp_int(cfg->ring_buffer_size > 0 ? cfg->ring_buffer_size : 3,
                                1, MAX_RING_BUFFERS);
    if (cfg->shader_cache_dir && cfg->shader_cache_dir[0]) {
        snprintf(ctx->cache_dir, sizeof(ctx->cache_dir), "%s", cfg->shader_cache_dir);
    }
    return 0;
}

static void draw_quad(const Smart2KRenderContext *ctx) {
    glBindVertexArray(ctx->vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

S2K_RENDER_API int smart2k_render_process_frame(Smart2KRenderContext *ctx,
                                                const Smart2KVideoFrame *frame,
                                                uint32_t *out_tex_id,
                                                int *out_w,
                                                int *out_h) {
    if (!ctx || !frame || !ctx->stats.gl_initialized) return -1;
    if (frame->width <= 0 || frame->height <= 0) return -1;

    int max_tex = ctx->stats.max_texture_size > 0 ? ctx->stats.max_texture_size : 4096;
    if (frame->width > max_tex || frame->height > max_tex) {
        RLOGE("Frame %dx%d exceeds GL_MAX_TEXTURE_SIZE=%d", frame->width, frame->height, max_tex);
        return -1;
    }

    int target_w = (ctx->cfg.output_w > 0) ? ctx->cfg.output_w : frame->width;
    int target_h = (ctx->cfg.output_h > 0) ? ctx->cfg.output_h : frame->height;
    int out_tw = target_w;
    int out_th = target_h;
    int vx = 0, vy = 0;
    smart2k_render_compute_viewport(frame->width, frame->height, target_w, target_h,
                                    &vx, &vy, &out_tw, &out_th);

    int use_fp16 = ctx->stats.supports_rgba16f &&
                   (frame->colorspace != S2K_COLOR_SDR_BT709 || frame->format == S2K_PIX_P010);

    if (ensure_target(&ctx->stage_a, frame->width, frame->height, use_fp16) != 0) {
        return -1;
    }

    /* Step 1: Convert input frame (OES / RGBA / NV12 / YUV420P / P010) to stage_a. */
    glBindFramebuffer(GL_FRAMEBUFFER, ctx->stage_a.fbo);
    glViewport(0, 0, frame->width, frame->height);

    if (frame->format == S2K_PIX_EXTERNAL_OES) {
        if (!ctx->prog_oes) {
            RLOGE("GL_OES_EGL_image_external_essl3 unsupported.");
            return -1;
        }
        glUseProgram(ctx->prog_oes);
        GLint mat_loc = glGetUniformLocation(ctx->prog_oes, "uTexMatrix");
        if (mat_loc >= 0) {
            glUniformMatrix4fv(mat_loc, 1, GL_FALSE, frame->tex_transform);
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, frame->oes_texture_id);
        glUniform1i(glGetUniformLocation(ctx->prog_oes, "uExternalTex"), 0);
        draw_quad(ctx);
    } else {
        glUseProgram(ctx->prog_yuv);
        set_identity_matrix(ctx->prog_yuv);
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uPixelFormat"), (int)frame->format);
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uColorSpace"), (int)frame->colorspace);
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uFullRange"),
                    frame->range == S2K_RANGE_FULL ? 1 : 0);

        if (frame->format == S2K_PIX_RGBA8 && frame->plane_data[0]) {
            upload_plane(ctx->plane_tex[0], frame->width, frame->height,
                         frame->plane_stride[0], frame->plane_data[0],
                         GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4);
        } else if (frame->format == S2K_PIX_NV12 && frame->plane_data[0] && frame->plane_data[1]) {
            upload_plane(ctx->plane_tex[0], frame->width, frame->height,
                         frame->plane_stride[0], frame->plane_data[0],
                         GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1);
            upload_plane(ctx->plane_tex[1], frame->width / 2, frame->height / 2,
                         frame->plane_stride[1], frame->plane_data[1],
                         GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2);
        } else if (frame->format == S2K_PIX_YUV420P &&
                   frame->plane_data[0] && frame->plane_data[1] && frame->plane_data[2]) {
            upload_plane(ctx->plane_tex[0], frame->width, frame->height,
                         frame->plane_stride[0], frame->plane_data[0],
                         GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1);
            upload_plane(ctx->plane_tex[1], frame->width / 2, frame->height / 2,
                         frame->plane_stride[1], frame->plane_data[1],
                         GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1);
            upload_plane(ctx->plane_tex[2], frame->width / 2, frame->height / 2,
                         frame->plane_stride[2], frame->plane_data[2],
                         GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1);
        } else if (frame->format == S2K_PIX_P010 && frame->plane_data[0] && frame->plane_data[1]) {
            if (!ctx->supports_norm16) {
                RLOGE("P010 requires GL_EXT_texture_norm16 on this GPU.");
                return -1;
            }
            upload_plane(ctx->plane_tex[0], frame->width, frame->height,
                         frame->plane_stride[0], frame->plane_data[0],
                         GL_R16_EXT, GL_RED, GL_UNSIGNED_SHORT, 2);
            upload_plane(ctx->plane_tex[1], frame->width / 2, frame->height / 2,
                         frame->plane_stride[1], frame->plane_data[1],
                         GL_RG16_EXT, GL_RG, GL_UNSIGNED_SHORT, 4);
        } else {
            RLOGE("Invalid frame planes for pixel format %d", (int)frame->format);
            return -1;
        }

        for (int i = 0; i < 3; ++i) {
            glActiveTexture(GL_TEXTURE0 + (GLenum)i);
            glBindTexture(GL_TEXTURE_2D, ctx->plane_tex[i]);
        }
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uTex0"), 0);
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uTex1"), 1);
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uTex2"), 2);
        draw_quad(ctx);
    }

    GLuint current_tex = ctx->stage_a.tex;

    /* Step 2: Optional HDR10 / HDR10+ / HLG tone mapping into stage_b. */
    if (ctx->cfg.enable_hdr_tonemap && frame->colorspace != S2K_COLOR_SDR_BT709) {
        if (ensure_target(&ctx->stage_b, frame->width, frame->height, 0) != 0) {
            return -1;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, ctx->stage_b.fbo);
        glViewport(0, 0, frame->width, frame->height);
        glUseProgram(ctx->prog_tonemap);
        set_identity_matrix(ctx->prog_tonemap);

        float max_nits = frame->hdr.max_cll > 100.0f ? frame->hdr.max_cll
                         : (frame->hdr.max_display_nits > 100.0f ? frame->hdr.max_display_nits : 1000.0f);
        float tgt_nits = frame->hdr.target_display_nits > 100.0f ? frame->hdr.target_display_nits : 450.0f;

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, current_tex);
        glUniform1i(glGetUniformLocation(ctx->prog_tonemap, "uSourceTex"), 0);
        glUniform1i(glGetUniformLocation(ctx->prog_tonemap, "uColorSpace"), (int)frame->colorspace);
        glUniform1f(glGetUniformLocation(ctx->prog_tonemap, "uMaxDisplayNits"), max_nits);
        glUniform1f(glGetUniformLocation(ctx->prog_tonemap, "uTargetNits"), tgt_nits);
        glUniform1i(glGetUniformLocation(ctx->prog_tonemap, "uHasHdr10Plus"),
                    frame->hdr.hdr10_plus.present ? 1 : 0);
        glUniform1f(glGetUniformLocation(ctx->prog_tonemap, "uHdr10PlusMaxRgb"),
                    frame->hdr.hdr10_plus.average_maxrgb > 50.0f
                        ? frame->hdr.hdr10_plus.average_maxrgb
                        : frame->hdr.hdr10_plus.maxscl[0]);
        glUniform1f(glGetUniformLocation(ctx->prog_tonemap, "uKneeX"),
                    frame->hdr.hdr10_plus.knee_point_x);
        glUniform1f(glGetUniformLocation(ctx->prog_tonemap, "uKneeY"),
                    frame->hdr.hdr10_plus.knee_point_y);
        draw_quad(ctx);
        current_tex = ctx->stage_b.tex;
    }

    /* Step 3: Select next ring buffer slot (wait gently on old fence only if reusing it). */
    RenderTarget *dst = &ctx->ring[ctx->ring_index];
    ctx->ring_index = (ctx->ring_index + 1) % ctx->ring_count;

    if (dst->fence) {
        /* Non-blocking poll first, short timeout only if GPU still owns oldest slot. */
        GLenum wait_res = glClientWaitSync(dst->fence, 0, 0);
        if (wait_res == GL_TIMEOUT_EXPIRED) {
            glClientWaitSync(dst->fence, GL_SYNC_FLUSH_COMMANDS_BIT, 5000000ULL /* 5 ms */);
        }
        glDeleteSync(dst->fence);
        dst->fence = NULL;
    }

    if (ensure_target(dst, out_tw, out_th, 0) != 0) {
        return -1;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, dst->fbo);
    glViewport(0, 0, out_tw, out_th);

    int downscaling = (out_tw < frame->width || out_th < frame->height);
    if (downscaling && ctx->cfg.enable_bicubic_downscale) {
        glUseProgram(ctx->prog_downscale);
        set_identity_matrix(ctx->prog_downscale);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, current_tex);
        glUniform1i(glGetUniformLocation(ctx->prog_downscale, "uSourceTex"), 0);
        glUniform2f(glGetUniformLocation(ctx->prog_downscale, "uSourceSize"),
                    (float)frame->width, (float)frame->height);
    } else {
        glUseProgram(ctx->prog_yuv);
        set_identity_matrix(ctx->prog_yuv);
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uPixelFormat"), 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, current_tex);
        glUniform1i(glGetUniformLocation(ctx->prog_yuv, "uTex0"), 0);
    }
    draw_quad(ctx);

    if (ctx->stats.supports_fence_sync) {
        dst->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glFlush();
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    ctx->stats.frames_rendered++;
    ctx->stats.last_output_tex = dst->tex;
    ctx->stats.last_output_w = out_tw;
    ctx->stats.last_output_h = out_th;

    if (out_tex_id) *out_tex_id = dst->tex;
    if (out_w) *out_w = out_tw;
    if (out_h) *out_h = out_th;
    return 0;
}

S2K_RENDER_API int smart2k_render_present(Smart2KRenderContext *ctx,
                                          uint32_t tex_id,
                                          int src_w,
                                          int src_h,
                                          int surface_w,
                                          int surface_h) {
    if (!ctx || !ctx->stats.gl_initialized || !tex_id) return -1;
    int vx = 0, vy = 0, vw = surface_w, vh = surface_h;
    smart2k_render_compute_viewport(src_w, src_h, surface_w, surface_h, &vx, &vy, &vw, &vh);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, surface_w, surface_h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glViewport(vx, vy, vw, vh);
    glUseProgram(ctx->prog_present);
    set_identity_matrix(ctx->prog_present);
    glUniform1i(glGetUniformLocation(ctx->prog_present, "uPixelFormat"), 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_id);
    glUniform1i(glGetUniformLocation(ctx->prog_present, "uTex0"), 0);
    draw_quad(ctx);
    return 0;
}

S2K_RENDER_API void smart2k_render_get_stats(const Smart2KRenderContext *ctx,
                                             Smart2KRenderStats *out_stats) {
    if (!out_stats) return;
    if (!ctx) {
        memset(out_stats, 0, sizeof(*out_stats));
        return;
    }
    *out_stats = ctx->stats;
}

S2K_RENDER_API void smart2k_render_destroy(Smart2KRenderContext *ctx) {
    if (!ctx) return;
    if (ctx->stats.gl_initialized) {
        destroy_target(&ctx->stage_a);
        destroy_target(&ctx->stage_b);
        for (int i = 0; i < MAX_RING_BUFFERS; ++i) {
            destroy_target(&ctx->ring[i]);
        }
        if (ctx->plane_tex[0]) glDeleteTextures(3, ctx->plane_tex);
        if (ctx->prog_yuv) glDeleteProgram(ctx->prog_yuv);
        if (ctx->prog_oes) glDeleteProgram(ctx->prog_oes);
        if (ctx->prog_tonemap) glDeleteProgram(ctx->prog_tonemap);
        if (ctx->prog_downscale) glDeleteProgram(ctx->prog_downscale);
        if (ctx->vao) glDeleteVertexArrays(1, &ctx->vao);
    }
    free(ctx);
}
