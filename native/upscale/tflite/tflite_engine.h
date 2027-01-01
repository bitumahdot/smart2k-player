#ifndef SMART2K_TFLITE_ENGINE_H
#define SMART2K_TFLITE_ENGINE_H

#include <cstdint>
#include <string>

namespace smart2k {
namespace tflite_ai {

constexpr int kTileSize = 256;
constexpr int kTileOverlap = 16;

enum class Status {
    OK = 0,
    ERR_DISABLED = 1,
    ERR_RES_FORBIDDEN = 2,      /* 4K or <=480p strictly prohibited */
    ERR_MODEL_NOT_FOUND = 3,    /* Real .tflite weights required (never fabricated) */
    ERR_RUNTIME_MISSING = 4,    /* libtensorflowlite_jni.so not present at runtime */
    ERR_LOAD_FAILED = 5,
    ERR_BUDGET_EXCEEDED = 6,    /* Auto-disabled to protect playback FPS */
    ERR_INVALID_INPUT = 7
};

struct Config {
    std::string model_path;
    std::string gpu_cache_dir;
    int cpu_threads = 4;
    bool prefer_gpu_delegate = true;
    float frame_budget_ms = 28.0f;
};

struct Stats {
    bool initialized = false;
    bool using_gpu_delegate = false;
    bool gpu_compat_checked = false;
    bool auto_disabled = false;
    int input_h = 0;
    int input_w = 0;
    int output_h = 0;
    int output_w = 0;
    int scale_factor = 1;
    float last_frame_ms = 0.0f;
    Status last_status = Status::ERR_DISABLED;
    std::string last_error;
};

/* Pure rule helper usable in host unit tests without Android or TFLite runtime. */
bool is_resolution_allowed_for_ai(int width, int height);

class TFLiteEngine {
public:
    TFLiteEngine() = default;
    ~TFLiteEngine();

    TFLiteEngine(const TFLiteEngine&) = delete;
    TFLiteEngine& operator=(const TFLiteEngine&) = delete;

    /* Lazy initialization: never called unless AI upscale is actually requested. */
    Status init(const Config& cfg);

    /*
     * Runs 256x256 overlap-tiled enhancement on an RGBA8 frame buffer.
     * Strictly rejects 4K and <=480p frames. Automatically disables AI when
     * frame inference exceeds frame_budget_ms so normal playback continues.
     */
    Status process_rgba_tiled(const uint8_t* src_rgba, int src_w, int src_h,
                              uint8_t* dst_rgba, int dst_w, int dst_h,
                              int* out_actual_w, int* out_actual_h);

    void release();
    const Stats& stats() const { return stats_; }
    bool is_ready() const { return stats_.initialized && !stats_.auto_disabled; }

private:
    bool load_runtime_symbols();
    void unload_runtime();

    Config cfg_;
    Stats stats_;

    void* lib_tflite_ = nullptr;
    void* lib_gpu_ = nullptr;
    void* model_ = nullptr;
    void* options_ = nullptr;
    void* gpu_delegate_ = nullptr;
    void* interpreter_ = nullptr;

    struct FnTable;
    FnTable* fn_ = nullptr;
};

}  // namespace tflite_ai
}  // namespace smart2k

#endif  // SMART2K_TFLITE_ENGINE_H
