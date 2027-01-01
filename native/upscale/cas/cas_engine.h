#ifndef SMART2K_CAS_ENGINE_H
#define SMART2K_CAS_ENGINE_H

#include <cstdint>
#include <string>

namespace smart2k {
namespace cas {

constexpr const char* kCasUpstreamRepo = "https://github.com/GPUOpen-Effects/FidelityFX-CAS";
constexpr const char* kCasUpstreamCommit = "9fabcc9a2c45f958aff55ddfda337e74ef894b7f";
constexpr float kCasAreaLimit = 4.0f;

/* Returns true when output area <= 4x input area (official AMD CAS scaling limit). */
inline bool cas_supports_scaling(int in_w, int in_h, int out_w, int out_h) {
    if (in_w <= 0 || in_h <= 0 || out_w <= 0 || out_h <= 0) return false;
    double area_ratio = (static_cast<double>(out_w) * out_h) / (static_cast<double>(in_w) * in_h);
    return area_ratio <= static_cast<double>(kCasAreaLimit);
}

class CasEngine {
public:
    CasEngine() = default;
    ~CasEngine();

    CasEngine(const CasEngine&) = delete;
    CasEngine& operator=(const CasEngine&) = delete;

    bool init();
    bool is_ready() const { return ready_; }
    const std::string& last_error() const { return last_error_; }

    /* Applies AMD FidelityFX CAS to input_tex and returns output GL texture ID (0 on failure). */
    uint32_t process(uint32_t input_tex, int in_w, int in_h, int out_w, int out_h, float sharpness);
    void release();

private:
    bool ensure_fbo(int w, int h);

    bool ready_ = false;
    uint32_t program_ = 0;
    uint32_t vao_ = 0;
    uint32_t fbo_ = 0;
    uint32_t tex_ = 0;
    int fbo_w_ = 0;
    int fbo_h_ = 0;
    std::string last_error_;
};

}  // namespace cas
}  // namespace smart2k

#endif  // SMART2K_CAS_ENGINE_H
