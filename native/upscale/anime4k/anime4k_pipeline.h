#ifndef SMART2K_ANIME4K_PIPELINE_H
#define SMART2K_ANIME4K_PIPELINE_H

#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>

namespace smart2k {
namespace anime4k {

constexpr const char* kUpstreamRepo = "https://github.com/bloc97/Anime4K";
constexpr const char* kUpstreamCommit = "7684e9586f8dcc738af08a1cdceb024cc184f426";

enum class Profile {
    OFF = 0,
    FAST = 1,            /* Clamp_Highlights + Upscale_CNN_x2_S + AutoDownscalePre */
    STABLE_MODE_A = 2,   /* Official Anime4K Mode A (Fast): Clamp + Restore_M + Upscale_M + AutoDownscale + Upscale_S */
    MODE_C_DENOISE = 3   /* Official Anime4K Mode C (Fast): Clamp + Upscale_Denoise_CNN_x2_M + AutoDownscale + Upscale_S */
};

struct ShaderPass {
    std::string desc;
    std::string hook = "MAIN";
    std::vector<std::string> binds;
    std::string save = "MAIN";
    std::string width_expr;
    std::string height_expr;
    std::string when_expr;
    int components = 4;
    std::string raw_body;     /* Exact untouched upstream GLSL pass body */
    std::string gles3_source; /* Transpiled GLSL ES 3.00 fragment shader */
};

struct TexDim {
    int w = 0;
    int h = 0;
};

/*
 * Pure C++ parser & transpiler usable in host unit tests WITHOUT an OpenGL ES context.
 */
std::vector<ShaderPass> parse_mpv_shader(const std::string& source, const std::string& shader_name);
std::string transpile_pass_to_gles3(const ShaderPass& pass);
double eval_rpn_expr(const std::string& expr,
                     const std::unordered_map<std::string, TexDim>& dims,
                     double fallback);
bool should_run_pass(const ShaderPass& pass,
                     const std::unordered_map<std::string, TexDim>& dims);

struct BuiltinShaderEntry {
    const char* name;
    const char* source;
};

const std::vector<BuiltinShaderEntry>& get_builtin_shaders();
const char* find_builtin_shader(const char* relative_name);

#if defined(__ANDROID__) || defined(SMART2K_ENABLE_GLES)
class Anime4KPipeline {
public:
    Anime4KPipeline() = default;
    ~Anime4KPipeline();

    Anime4KPipeline(const Anime4KPipeline&) = delete;
    Anime4KPipeline& operator=(const Anime4KPipeline&) = delete;

    /* Lazy init: compiles only the requested profile shaders. */
    bool init(Profile profile, bool enable_denoise = false);
    bool is_ready() const { return ready_; }
    Profile profile() const { return profile_; }
    const std::string& last_error() const { return last_error_; }

    /*
     * Runs the upstream Anime4K multi-pass shader pipeline from input_tex (in_w x in_h)
     * targeting out_w x out_h. Intermediate CNN passes use GL_RGBA16F.
     * Returns resulting GL texture ID (0 on failure).
     */
    uint32_t process(uint32_t input_tex, int in_w, int in_h, int out_w, int out_h);

    void release();

private:
    struct CompiledPass {
        ShaderPass meta;
        uint32_t program = 0;
    };
    struct FboSlot {
        uint32_t fbo = 0;
        uint32_t tex = 0;
        int w = 0;
        int h = 0;
        bool fp16 = false;
    };

    bool load_shader_source(const char* rel_path, const std::string& src);
    bool check_fp16_support();
    FboSlot& get_or_alloc_fbo(const std::string& name, int w, int h, bool fp16);
    void free_fbos();

    Profile profile_ = Profile::OFF;
    bool ready_ = false;
    bool supports_fp16_fbo_ = false;
    uint32_t vao_ = 0;
    std::vector<CompiledPass> passes_;
    std::unordered_map<std::string, FboSlot> fbos_;
    std::string last_error_;
};
#endif

}  // namespace anime4k
}  // namespace smart2k

#endif  // SMART2K_ANIME4K_PIPELINE_H
