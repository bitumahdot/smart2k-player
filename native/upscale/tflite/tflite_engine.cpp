#include "tflite_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <sys/stat.h>
#include <vector>

#if defined(SMART2K_HAS_LITERT_HEADERS)
#  include "tflite/c/c_api.h"
#  include "tflite/delegates/gpu/delegate.h"
#  include "tflite/delegates/gpu/delegate_options.h"
#else
/* Minimal ABI-compatible forward declarations when built without LiteRT headers (host tests). */
typedef struct TfLiteModel TfLiteModel;
typedef struct TfLiteInterpreterOptions TfLiteInterpreterOptions;
typedef struct TfLiteInterpreter TfLiteInterpreter;
typedef struct TfLiteTensor TfLiteTensor;
typedef struct TfLiteDelegate TfLiteDelegate;
typedef enum { kTfLiteOk = 0, kTfLiteError = 1 } TfLiteStatus;
typedef enum { kTfLiteNoType = 0, kTfLiteFloat32 = 1 } TfLiteType;
enum {
    TFLITE_GPU_INFERENCE_PREFERENCE_SUSTAINED_SPEED = 1,
    TFLITE_GPU_INFERENCE_PRIORITY_AUTO = 0,
    TFLITE_GPU_INFERENCE_PRIORITY_MIN_LATENCY = 2,
    TFLITE_GPU_EXPERIMENTAL_FLAGS_ENABLE_QUANT = 1 << 0,
    TFLITE_GPU_EXPERIMENTAL_FLAGS_ENABLE_SERIALIZATION = 1 << 3
};
typedef struct {
    int32_t is_precision_loss_allowed;
    int32_t inference_preference;
    int32_t inference_priority1;
    int32_t inference_priority2;
    int32_t inference_priority3;
    int64_t experimental_flags;
    int32_t max_delegated_partitions;
    const char* serialization_dir;
    const char* model_token;
} TfLiteGpuDelegateOptionsV2;
#endif

#ifdef __ANDROID__
#  include <android/log.h>
#  define AI_LOGI(...) __android_log_print(ANDROID_LOG_INFO,  "Smart2KTFLite", __VA_ARGS__)
#  define AI_LOGW(...) __android_log_print(ANDROID_LOG_WARN,  "Smart2KTFLite", __VA_ARGS__)
#  define AI_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "Smart2KTFLite", __VA_ARGS__)
#else
#  define AI_LOGI(...) do { std::fprintf(stdout, "[TFLite] " __VA_ARGS__); std::fputc('\n', stdout); } while (0)
#  define AI_LOGW(...) do { std::fprintf(stderr, "[TFLite WARN] " __VA_ARGS__); std::fputc('\n', stderr); } while (0)
#  define AI_LOGE(...) do { std::fprintf(stderr, "[TFLite ERR] " __VA_ARGS__); std::fputc('\n', stderr); } while (0)
#endif

namespace smart2k {
namespace tflite_ai {

bool is_resolution_allowed_for_ai(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    int long_edge = std::max(width, height);
    int short_edge = std::min(width, height);

    /* Never run AI on 4K or 1440p. */
    if (long_edge > 1920 || short_edge > 1088) return false;
    /* Allow only 720p and 1080p classes (reject <=480p). */
    bool is_720p_or_1080p = (long_edge >= 1100 || short_edge >= 650);
    return is_720p_or_1080p;
}

static bool file_exists(const std::string& path) {
    if (path.empty()) return false;
    struct stat st{};
    return (stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0);
}

struct TFLiteEngine::FnTable {
    TfLiteModel* (*model_create_from_file)(const char*);
    void (*model_delete)(TfLiteModel*);
    TfLiteInterpreterOptions* (*options_create)();
    void (*options_delete)(TfLiteInterpreterOptions*);
    void (*options_set_num_threads)(TfLiteInterpreterOptions*, int32_t);
    void (*options_add_delegate)(TfLiteInterpreterOptions*, TfLiteDelegate*);
    TfLiteInterpreter* (*interpreter_create)(const TfLiteModel*, const TfLiteInterpreterOptions*);
    void (*interpreter_delete)(TfLiteInterpreter*);
    TfLiteStatus (*interpreter_allocate_tensors)(TfLiteInterpreter*);
    TfLiteStatus (*interpreter_invoke)(TfLiteInterpreter*);
    TfLiteTensor* (*interpreter_get_input_tensor)(TfLiteInterpreter*, int32_t);
    const TfLiteTensor* (*interpreter_get_output_tensor)(const TfLiteInterpreter*, int32_t);
    int32_t (*tensor_num_dims)(const TfLiteTensor*);
    int32_t (*tensor_dim)(const TfLiteTensor*, int32_t);
    TfLiteType (*tensor_type)(const TfLiteTensor*);
    TfLiteStatus (*tensor_copy_from_buffer)(TfLiteTensor*, const void*, size_t);
    TfLiteStatus (*tensor_copy_to_buffer)(const TfLiteTensor*, void*, size_t);

    TfLiteGpuDelegateOptionsV2 (*gpu_options_default)();
    TfLiteDelegate* (*gpu_delegate_create)(const TfLiteGpuDelegateOptionsV2*);
    void (*gpu_delegate_delete)(TfLiteDelegate*);
};

TFLiteEngine::~TFLiteEngine() {
    release();
}

bool TFLiteEngine::load_runtime_symbols() {
    if (fn_) return true;

    /* Load LiteRT/TFLite runtime dynamically so host apps without AI libs still load libsmart2k_upscale.so cleanly. */
    lib_tflite_ = dlopen("libtensorflowlite_jni.so", RTLD_LAZY | RTLD_LOCAL);
    if (!lib_tflite_) {
        lib_tflite_ = dlopen("libtensorflowlite_c.so", RTLD_LAZY | RTLD_LOCAL);
    }
    if (!lib_tflite_) {
        stats_.last_error = "LiteRT/TFLite runtime shared library not found (expected libtensorflowlite_jni.so).";
        AI_LOGW("%s", stats_.last_error.c_str());
        return false;
    }

    auto* t = new FnTable{};
    #define LOAD_SYM(field, name) \
        t->field = reinterpret_cast<decltype(t->field)>(dlsym(lib_tflite_, name)); \
        if (!t->field) { \
            stats_.last_error = std::string("Missing TFLite symbol: ") + name; \
            delete t; \
            dlclose(lib_tflite_); \
            lib_tflite_ = nullptr; \
            return false; \
        }

    LOAD_SYM(model_create_from_file, "TfLiteModelCreateFromFile");
    LOAD_SYM(model_delete, "TfLiteModelDelete");
    LOAD_SYM(options_create, "TfLiteInterpreterOptionsCreate");
    LOAD_SYM(options_delete, "TfLiteInterpreterOptionsDelete");
    LOAD_SYM(options_set_num_threads, "TfLiteInterpreterOptionsSetNumThreads");
    LOAD_SYM(options_add_delegate, "TfLiteInterpreterOptionsAddDelegate");
    LOAD_SYM(interpreter_create, "TfLiteInterpreterCreate");
    LOAD_SYM(interpreter_delete, "TfLiteInterpreterDelete");
    LOAD_SYM(interpreter_allocate_tensors, "TfLiteInterpreterAllocateTensors");
    LOAD_SYM(interpreter_invoke, "TfLiteInterpreterInvoke");
    LOAD_SYM(interpreter_get_input_tensor, "TfLiteInterpreterGetInputTensor");
    LOAD_SYM(interpreter_get_output_tensor, "TfLiteInterpreterGetOutputTensor");
    LOAD_SYM(tensor_num_dims, "TfLiteTensorNumDims");
    LOAD_SYM(tensor_dim, "TfLiteTensorDim");
    LOAD_SYM(tensor_type, "TfLiteTensorType");
    LOAD_SYM(tensor_copy_from_buffer, "TfLiteTensorCopyFromBuffer");
    LOAD_SYM(tensor_copy_to_buffer, "TfLiteTensorCopyToBuffer");
    #undef LOAD_SYM

    if (cfg_.prefer_gpu_delegate) {
        lib_gpu_ = dlopen("libtensorflowlite_gpu_jni.so", RTLD_LAZY | RTLD_LOCAL);
        if (lib_gpu_) {
            t->gpu_options_default = reinterpret_cast<decltype(t->gpu_options_default)>(
                dlsym(lib_gpu_, "TfLiteGpuDelegateOptionsV2Default"));
            t->gpu_delegate_create = reinterpret_cast<decltype(t->gpu_delegate_create)>(
                dlsym(lib_gpu_, "TfLiteGpuDelegateV2Create"));
            t->gpu_delegate_delete = reinterpret_cast<decltype(t->gpu_delegate_delete)>(
                dlsym(lib_gpu_, "TfLiteGpuDelegateV2Delete"));
            if (!t->gpu_options_default || !t->gpu_delegate_create || !t->gpu_delegate_delete) {
                AI_LOGW("GPU delegate library loaded without expected V2 symbols; using CPU fallback.");
                dlclose(lib_gpu_);
                lib_gpu_ = nullptr;
                t->gpu_options_default = nullptr;
                t->gpu_delegate_create = nullptr;
                t->gpu_delegate_delete = nullptr;
            }
        } else {
            AI_LOGW("libtensorflowlite_gpu_jni.so unavailable; using CPU fallback.");
        }
    }

    fn_ = t;
    return true;
}

Status TFLiteEngine::init(const Config& cfg) {
    release();
    cfg_ = cfg;
    stats_ = Stats{};

    if (!file_exists(cfg.model_path)) {
        stats_.last_status = Status::ERR_MODEL_NOT_FOUND;
        stats_.last_error = "No compatible .tflite model file found at: " + cfg.model_path +
                            ". Smart2K does not bundle or fabricate fake model weights.";
        AI_LOGW("%s", stats_.last_error.c_str());
        return stats_.last_status;
    }

    if (!load_runtime_symbols()) {
        stats_.last_status = Status::ERR_RUNTIME_MISSING;
        return stats_.last_status;
    }

    model_ = fn_->model_create_from_file(cfg.model_path.c_str());
    if (!model_) {
        stats_.last_status = Status::ERR_LOAD_FAILED;
        stats_.last_error = "TfLiteModelCreateFromFile failed for " + cfg.model_path;
        release();
        return stats_.last_status;
    }

    auto try_create = [&](bool use_gpu) -> bool {
        TfLiteInterpreterOptions* opts = fn_->options_create();
        if (!opts) return false;
        fn_->options_set_num_threads(opts, std::max(1, std::min(4, cfg.cpu_threads)));

        TfLiteDelegate* del = nullptr;
        if (use_gpu && fn_->gpu_delegate_create && fn_->gpu_options_default) {
            TfLiteGpuDelegateOptionsV2 gopt = fn_->gpu_options_default();
            gopt.is_precision_loss_allowed = 1; /* Allow FP16 on Adreno 619 for throughput */
            gopt.inference_preference = TFLITE_GPU_INFERENCE_PREFERENCE_SUSTAINED_SPEED;
            gopt.inference_priority1 = TFLITE_GPU_INFERENCE_PRIORITY_MIN_LATENCY;
            gopt.inference_priority2 = TFLITE_GPU_INFERENCE_PRIORITY_AUTO;
            gopt.inference_priority3 = TFLITE_GPU_INFERENCE_PRIORITY_AUTO;
            if (!cfg.gpu_cache_dir.empty()) {
                gopt.experimental_flags |= TFLITE_GPU_EXPERIMENTAL_FLAGS_ENABLE_SERIALIZATION;
                gopt.serialization_dir = cfg.gpu_cache_dir.c_str();
                gopt.model_token = "smart2k_sr_v1";
            }
            del = fn_->gpu_delegate_create(&gopt);
            stats_.gpu_compat_checked = true;
            if (!del) {
                fn_->options_delete(opts);
                return false;
            }
            fn_->options_add_delegate(opts, del);
        }

        TfLiteInterpreter* interp = fn_->interpreter_create(static_cast<TfLiteModel*>(model_), opts);
        if (!interp || fn_->interpreter_allocate_tensors(interp) != kTfLiteOk) {
            if (interp) fn_->interpreter_delete(interp);
            if (del && fn_->gpu_delegate_delete) fn_->gpu_delegate_delete(del);
            fn_->options_delete(opts);
            return false;
        }

        options_ = opts;
        gpu_delegate_ = del;
        interpreter_ = interp;
        stats_.using_gpu_delegate = (del != nullptr);
        return true;
    };

    bool ok = false;
    if (cfg.prefer_gpu_delegate) {
        ok = try_create(true);
        if (!ok) {
            AI_LOGW("GPU delegate incompatible with model/device; falling back to CPU interpreter.");
        }
    }
    if (!ok) {
        ok = try_create(false);
    }
    if (!ok) {
        stats_.last_status = Status::ERR_LOAD_FAILED;
        stats_.last_error = "Failed to initialize LiteRT/TFLite interpreter on GPU and CPU.";
        release();
        return stats_.last_status;
    }

    auto* interp = static_cast<TfLiteInterpreter*>(interpreter_);
    TfLiteTensor* in_t = fn_->interpreter_get_input_tensor(interp, 0);
    const TfLiteTensor* out_t = fn_->interpreter_get_output_tensor(interp, 0);
    if (!in_t || !out_t ||
        fn_->tensor_num_dims(in_t) != 4 || fn_->tensor_num_dims(out_t) != 4 ||
        fn_->tensor_type(in_t) != kTfLiteFloat32 || fn_->tensor_type(out_t) != kTfLiteFloat32 ||
        fn_->tensor_dim(in_t, 3) != 3 || fn_->tensor_dim(out_t, 3) != 3) {
        stats_.last_status = Status::ERR_LOAD_FAILED;
        stats_.last_error = "Expected NHWC float32 RGB input/output tensors ([1,H,W,3]).";
        release();
        return stats_.last_status;
    }

    stats_.input_h = fn_->tensor_dim(in_t, 1);
    stats_.input_w = fn_->tensor_dim(in_t, 2);
    stats_.output_h = fn_->tensor_dim(out_t, 1);
    stats_.output_w = fn_->tensor_dim(out_t, 2);
    stats_.scale_factor = (stats_.input_w > 0) ? (stats_.output_w / stats_.input_w) : 1;
    if (stats_.scale_factor < 1 || stats_.scale_factor > 4) {
        stats_.last_status = Status::ERR_LOAD_FAILED;
        stats_.last_error = "Unsupported model scale factor.";
        release();
        return stats_.last_status;
    }

    stats_.initialized = true;
    stats_.last_status = Status::OK;
    AI_LOGI("TFLite ready: in=[1,%d,%d,3] out=[1,%d,%d,3] scale=%dx gpu=%d",
            stats_.input_h, stats_.input_w, stats_.output_h, stats_.output_w,
            stats_.scale_factor, stats_.using_gpu_delegate ? 1 : 0);
    return Status::OK;
}

Status TFLiteEngine::process_rgba_tiled(const uint8_t* src_rgba, int src_w, int src_h,
                                        uint8_t* dst_rgba, int dst_w, int dst_h,
                                        int* out_actual_w, int* out_actual_h) {
    if (!src_rgba || !dst_rgba || src_w <= 0 || src_h <= 0) {
        return Status::ERR_INVALID_INPUT;
    }
    if (!is_resolution_allowed_for_ai(src_w, src_h)) {
        stats_.last_status = Status::ERR_RES_FORBIDDEN;
        stats_.last_error = "AI inference strictly restricted to 720p and 1080p (never 4K).";
        return stats_.last_status;
    }
    if (!stats_.initialized || stats_.auto_disabled || !interpreter_) {
        return stats_.auto_disabled ? Status::ERR_BUDGET_EXCEEDED : stats_.last_status;
    }

    const int tile_h = (stats_.input_h > 0) ? stats_.input_h : kTileSize;
    const int tile_w = (stats_.input_w > 0) ? stats_.input_w : kTileSize;
    const int scale = stats_.scale_factor;
    const int expected_w = src_w * scale;
    const int expected_h = src_h * scale;
    if (dst_w < expected_w || dst_h < expected_h) {
        return Status::ERR_INVALID_INPUT;
    }

    auto t0 = std::chrono::steady_clock::now();

    std::vector<float> accum(static_cast<size_t>(expected_w) * expected_h * 3, 0.0f);
    std::vector<float> weight(static_cast<size_t>(expected_w) * expected_h, 0.0f);
    std::vector<float> tile_in(static_cast<size_t>(tile_h) * tile_w * 3, 0.0f);
    std::vector<float> tile_out(static_cast<size_t>(tile_h * scale) * (tile_w * scale) * 3, 0.0f);

    const int step_w = std::max(1, tile_w - 2 * kTileOverlap);
    const int step_h = std::max(1, tile_h - 2 * kTileOverlap);

    auto* interp = static_cast<TfLiteInterpreter*>(interpreter_);
    TfLiteTensor* in_t = fn_->interpreter_get_input_tensor(interp, 0);
    const TfLiteTensor* out_t = fn_->interpreter_get_output_tensor(interp, 0);

    for (int ty = 0; ty < src_h; ty += step_h) {
        for (int tx = 0; tx < src_w; tx += step_w) {
            /* Clamp tile start cleanly inside frame borders. */
            int x0 = std::min(tx, std::max(0, src_w - tile_w));
            int y0 = std::min(ty, std::max(0, src_h - tile_h));

            for (int y = 0; y < tile_h; ++y) {
                int sy = std::min(src_h - 1, y0 + y);
                for (int x = 0; x < tile_w; ++x) {
                    int sx = std::min(src_w - 1, x0 + x);
                    const uint8_t* p = src_rgba + (static_cast<size_t>(sy) * src_w + sx) * 4;
                    float* dst = tile_in.data() + (static_cast<size_t>(y) * tile_w + x) * 3;
                    dst[0] = p[0] * (1.0f / 255.0f);
                    dst[1] = p[1] * (1.0f / 255.0f);
                    dst[2] = p[2] * (1.0f / 255.0f);
                }
            }

            if (fn_->tensor_copy_from_buffer(in_t, tile_in.data(),
                                             tile_in.size() * sizeof(float)) != kTfLiteOk ||
                fn_->interpreter_invoke(interp) != kTfLiteOk ||
                fn_->tensor_copy_to_buffer(out_t, tile_out.data(),
                                           tile_out.size() * sizeof(float)) != kTfLiteOk) {
                stats_.last_status = Status::ERR_LOAD_FAILED;
                stats_.last_error = "TFLite tiled invocation failed.";
                return stats_.last_status;
            }

            int out_th = tile_h * scale;
            int out_tw = tile_w * scale;
            int out_ov = kTileOverlap * scale;

            for (int oy = 0; oy < out_th; ++oy) {
                int gy = y0 * scale + oy;
                if (gy >= expected_h) continue;
                float wy = 1.0f;
                if (y0 > 0 && oy < out_ov) wy = static_cast<float>(oy + 1) / (out_ov + 1);
                if (y0 + tile_h < src_h && oy >= out_th - out_ov) {
                    wy = std::min(wy, static_cast<float>(out_th - oy) / (out_ov + 1));
                }

                for (int ox = 0; ox < out_tw; ++ox) {
                    int gx = x0 * scale + ox;
                    if (gx >= expected_w) continue;
                    float wx = 1.0f;
                    if (x0 > 0 && ox < out_ov) wx = static_cast<float>(ox + 1) / (out_ov + 1);
                    if (x0 + tile_w < src_w && ox >= out_tw - out_ov) {
                        wx = std::min(wx, static_cast<float>(out_tw - ox) / (out_ov + 1));
                    }

                    float w = wx * wy;
                    size_t pidx = static_cast<size_t>(gy) * expected_w + gx;
                    const float* op = tile_out.data() + (static_cast<size_t>(oy) * out_tw + ox) * 3;
                    accum[pidx * 3 + 0] += op[0] * w;
                    accum[pidx * 3 + 1] += op[1] * w;
                    accum[pidx * 3 + 2] += op[2] * w;
                    weight[pidx] += w;
                }
            }
            if (x0 + tile_w >= src_w) break;
        }
        if (ty + tile_h >= src_h) break;
    }

    for (int i = 0; i < expected_w * expected_h; ++i) {
        float inv_w = (weight[i] > 1e-6f) ? (1.0f / weight[i]) : 1.0f;
        uint8_t* dp = dst_rgba + static_cast<size_t>(i) * 4;
        dp[0] = static_cast<uint8_t>(std::clamp(accum[i * 3 + 0] * inv_w, 0.0f, 1.0f) * 255.0f + 0.5f);
        dp[1] = static_cast<uint8_t>(std::clamp(accum[i * 3 + 1] * inv_w, 0.0f, 1.0f) * 255.0f + 0.5f);
        dp[2] = static_cast<uint8_t>(std::clamp(accum[i * 3 + 2] * inv_w, 0.0f, 1.0f) * 255.0f + 0.5f);
        dp[3] = 255;
    }

    auto t1 = std::chrono::steady_clock::now();
    stats_.last_frame_ms = std::chrono::duration<float, std::milli>(t1 - t0).count();
    if (out_actual_w) *out_actual_w = expected_w;
    if (out_actual_h) *out_actual_h = expected_h;

    if (cfg_.frame_budget_ms > 0.0f && stats_.last_frame_ms > cfg_.frame_budget_ms) {
        stats_.auto_disabled = true;
        stats_.last_status = Status::ERR_BUDGET_EXCEEDED;
        stats_.last_error = "AI frame time exceeded playback budget; auto-disabled to keep smooth playback.";
        AI_LOGW("AI %.2fms > budget %.2fms; auto-disabling AI.", stats_.last_frame_ms, cfg_.frame_budget_ms);
        return stats_.last_status;
    }

    stats_.last_status = Status::OK;
    return Status::OK;
}

void TFLiteEngine::unload_runtime() {
    if (lib_gpu_) {
        dlclose(lib_gpu_);
        lib_gpu_ = nullptr;
    }
    if (lib_tflite_) {
        dlclose(lib_tflite_);
        lib_tflite_ = nullptr;
    }
    delete fn_;
    fn_ = nullptr;
}

void TFLiteEngine::release() {
    if (fn_) {
        if (interpreter_) {
            fn_->interpreter_delete(static_cast<TfLiteInterpreter*>(interpreter_));
            interpreter_ = nullptr;
        }
        if (gpu_delegate_ && fn_->gpu_delegate_delete) {
            fn_->gpu_delegate_delete(static_cast<TfLiteDelegate*>(gpu_delegate_));
            gpu_delegate_ = nullptr;
        }
        if (options_) {
            fn_->options_delete(static_cast<TfLiteInterpreterOptions*>(options_));
            options_ = nullptr;
        }
        if (model_) {
            fn_->model_delete(static_cast<TfLiteModel*>(model_));
            model_ = nullptr;
        }
    }
    unload_runtime();
    stats_.initialized = false;
    stats_.using_gpu_delegate = false;
}

}  // namespace tflite_ai
}  // namespace smart2k
