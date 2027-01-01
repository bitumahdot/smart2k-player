#include "upscale_engine.h"

#include "anime4k/anime4k_pipeline.h"
#include "cas/cas_engine.h"
#include "tflite/tflite_engine.h"

#include <cstdio>
#include <cstring>
#include <string>

struct Smart2KUpscaleContext {
    Smart2KUpscaleParams params{};
    std::string model_path_copy;
    std::string cache_dir_copy;
    smart2k::anime4k::Anime4KPipeline anime4k;
    smart2k::cas::CasEngine cas;
    smart2k::tflite_ai::TFLiteEngine tflite;
    std::string last_error;
};

S2K_UP_API Smart2KUpscaleContext *smart2k_upscale_create(void) {
    /* Strictly dormant on creation: zero shaders, zero models, zero GPU delegates allocated. */
    return new Smart2KUpscaleContext();
}

S2K_UP_API int smart2k_upscale_configure(Smart2KUpscaleContext *ctx,
                                         const Smart2KUpscaleParams *params) {
    if (!ctx || !params) return -1;
    ctx->params = *params;
    ctx->model_path_copy = params->model_path ? params->model_path : "";
    ctx->cache_dir_copy = params->cache_dir ? params->cache_dir : "";
    ctx->params.model_path = ctx->model_path_copy.empty() ? nullptr : ctx->model_path_copy.c_str();
    ctx->params.cache_dir = ctx->cache_dir_copy.empty() ? nullptr : ctx->cache_dir_copy.c_str();
    ctx->last_error.clear();

    if (!params->upscale_on) {
        /* When Upscale is disabled, ensure all optional resources are released. */
        ctx->anime4k.release();
        ctx->cas.release();
        ctx->tflite.release();
        return 0;
    }

    if (!params->use_anime4k) {
        ctx->anime4k.release();
    }
    if (!params->use_cas) {
        ctx->cas.release();
    }
    if (!params->use_tflite) {
        ctx->tflite.release();
    }
    return 0;
}

S2K_UP_API uint32_t smart2k_upscale_process_gl(Smart2KUpscaleContext *ctx,
                                               uint32_t input_tex,
                                               int in_w, int in_h,
                                               int out_w, int out_h) {
    if (!ctx || !input_tex) return input_tex;
    if (!ctx->params.upscale_on) return input_tex;

    uint32_t cur_tex = input_tex;
    int cur_w = in_w;
    int cur_h = in_h;

    if (ctx->params.use_anime4k) {
        auto desired = smart2k::anime4k::Profile::FAST;
        if (ctx->params.anime4k_profile == 2) {
            desired = smart2k::anime4k::Profile::STABLE_MODE_A;
        } else if (ctx->params.anime4k_profile == 3) {
            desired = smart2k::anime4k::Profile::MODE_C_DENOISE;
        }
        if (!ctx->anime4k.is_ready() || ctx->anime4k.profile() != desired) {
            if (!ctx->anime4k.init(desired, ctx->params.anime4k_denoise != 0)) {
                ctx->last_error = ctx->anime4k.last_error();
            }
        }
        if (ctx->anime4k.is_ready()) {
            uint32_t a4k_out = ctx->anime4k.process(cur_tex, cur_w, cur_h, out_w, out_h);
            if (a4k_out != 0) {
                cur_tex = a4k_out;
                cur_w = out_w;
                cur_h = out_h;
            }
        }
    }

    if (ctx->params.use_cas) {
        if (!ctx->cas.is_ready()) {
            if (!ctx->cas.init()) {
                ctx->last_error = ctx->cas.last_error();
            }
        }
        if (ctx->cas.is_ready()) {
            uint32_t cas_out = ctx->cas.process(cur_tex, cur_w, cur_h, out_w, out_h,
                                                ctx->params.cas_sharpness);
            if (cas_out != 0) {
                cur_tex = cas_out;
            }
        }
    }

    return cur_tex;
}

S2K_UP_API int smart2k_upscale_process_ai_rgba(Smart2KUpscaleContext *ctx,
                                               const uint8_t *src_rgba,
                                               int src_w, int src_h,
                                               uint8_t *dst_rgba,
                                               int dst_w, int dst_h,
                                               int *out_actual_w,
                                               int *out_actual_h) {
    if (!ctx) return -1;
    if (!ctx->params.upscale_on || !ctx->params.use_tflite) {
        return static_cast<int>(smart2k::tflite_ai::Status::ERR_DISABLED);
    }
    if (!smart2k::tflite_ai::is_resolution_allowed_for_ai(src_w, src_h)) {
        ctx->last_error = "AI strictly disabled on 4K, 1440p, and <=480p video.";
        return static_cast<int>(smart2k::tflite_ai::Status::ERR_RES_FORBIDDEN);
    }

    if (!ctx->tflite.is_ready() && !ctx->tflite.stats().auto_disabled) {
        smart2k::tflite_ai::Config cfg;
        cfg.model_path = ctx->model_path_copy;
        cfg.gpu_cache_dir = ctx->cache_dir_copy;
        cfg.prefer_gpu_delegate = true;
        cfg.cpu_threads = 4;
        cfg.frame_budget_ms = (ctx->params.ai_frame_budget_ms > 0.0f)
                                  ? ctx->params.ai_frame_budget_ms : 28.0f;
        auto st = ctx->tflite.init(cfg);
        if (st != smart2k::tflite_ai::Status::OK) {
            ctx->last_error = ctx->tflite.stats().last_error;
            return static_cast<int>(st);
        }
    }

    auto st = ctx->tflite.process_rgba_tiled(src_rgba, src_w, src_h, dst_rgba, dst_w, dst_h,
                                             out_actual_w, out_actual_h);
    if (st != smart2k::tflite_ai::Status::OK) {
        ctx->last_error = ctx->tflite.stats().last_error;
    }
    return static_cast<int>(st);
}

S2K_UP_API void smart2k_upscale_get_status(const Smart2KUpscaleContext *ctx,
                                           Smart2KUpscaleStatus *out_status) {
    if (!out_status) return;
    std::memset(out_status, 0, sizeof(*out_status));
    std::snprintf(out_status->anime4k_commit, sizeof(out_status->anime4k_commit),
                  "%s", smart2k::anime4k::kUpstreamCommit);
    if (!ctx) return;

    out_status->anime4k_initialized = ctx->anime4k.is_ready() ? 1 : 0;
    out_status->cas_initialized = ctx->cas.is_ready() ? 1 : 0;
    out_status->tflite_initialized = ctx->tflite.stats().initialized ? 1 : 0;
    out_status->tflite_using_gpu = ctx->tflite.stats().using_gpu_delegate ? 1 : 0;
    out_status->tflite_auto_disabled = ctx->tflite.stats().auto_disabled ? 1 : 0;
    out_status->tflite_status = static_cast<int>(ctx->tflite.stats().last_status);
    out_status->last_ai_ms = ctx->tflite.stats().last_frame_ms;
    std::snprintf(out_status->last_error, sizeof(out_status->last_error),
                  "%s", ctx->last_error.c_str());
}

S2K_UP_API const char *smart2k_upscale_anime4k_commit(void) {
    return smart2k::anime4k::kUpstreamCommit;
}

S2K_UP_API void smart2k_upscale_destroy(Smart2KUpscaleContext *ctx) {
    delete ctx;
}
