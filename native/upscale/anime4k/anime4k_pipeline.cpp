#include "anime4k_pipeline.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <unordered_set>

#if defined(__ANDROID__) || defined(SMART2K_ENABLE_GLES)
#  include <GLES3/gl3.h>
#  ifdef __ANDROID__
#    include <android/log.h>
#    define A4K_LOGI(...) __android_log_print(ANDROID_LOG_INFO,  "Smart2KAnime4K", __VA_ARGS__)
#    define A4K_LOGW(...) __android_log_print(ANDROID_LOG_WARN,  "Smart2KAnime4K", __VA_ARGS__)
#    define A4K_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "Smart2KAnime4K", __VA_ARGS__)
#  else
#    include <cstdio>
#    define A4K_LOGI(...) do { std::fprintf(stdout, "[Anime4K] " __VA_ARGS__); std::fputc('\n', stdout); } while (0)
#    define A4K_LOGW(...) do { std::fprintf(stderr, "[Anime4K WARN] " __VA_ARGS__); std::fputc('\n', stderr); } while (0)
#    define A4K_LOGE(...) do { std::fprintf(stderr, "[Anime4K ERR] " __VA_ARGS__); std::fputc('\n', stderr); } while (0)
#  endif
#endif

/* Optional generated header with exact upstream bloc97/Anime4K shaders embedded by CMake. */
#if defined(SMART2K_HAS_EMBEDDED_ANIME4K)
#  include "anime4k_shaders_embedded.h"
#endif

namespace smart2k {
namespace anime4k {

namespace {

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

bool starts_with(const std::string& s, const char* prefix) {
    size_t n = std::char_traits<char>::length(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

bool is_numeric(const std::string& tok) {
    if (tok.empty()) return false;
    char* end = nullptr;
    (void)std::strtod(tok.c_str(), &end);
    return end && *end == '\0';
}

double lookup_dim_token(const std::string& tok,
                        const std::unordered_map<std::string, TexDim>& dims,
                        bool* found) {
    *found = false;
    size_t dot = tok.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= tok.size()) {
        return 0.0;
    }
    std::string tex = tok.substr(0, dot);
    std::string prop = tok.substr(dot + 1);
    auto it = dims.find(tex);
    if (it == dims.end()) {
        /* HOOKED aliases to MAIN if caller did not explicitly insert HOOKED. */
        if (tex == "HOOKED") it = dims.find("MAIN");
        if (it == dims.end()) return 0.0;
    }
    if (prop == "w") {
        *found = true;
        return static_cast<double>(it->second.w);
    }
    if (prop == "h") {
        *found = true;
        return static_cast<double>(it->second.h);
    }
    return 0.0;
}

}  // namespace

std::vector<ShaderPass> parse_mpv_shader(const std::string& source, const std::string& shader_name) {
    std::vector<ShaderPass> passes;
    std::istringstream iss(source);
    std::string line;
    ShaderPass cur;
    bool in_pass = false;
    bool has_save = false;

    auto flush = [&]() {
        if (!in_pass) return;
        if (!has_save) {
            cur.save = cur.hook;
        }
        cur.gles3_source = transpile_pass_to_gles3(cur);
        passes.push_back(std::move(cur));
        cur = ShaderPass{};
        in_pass = false;
        has_save = false;
    };

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string t = trim(line);

        if (starts_with(t, "//!DESC")) {
            /* A new //!DESC starts a new shader pass when body or prior directives exist. */
            if (in_pass && (!trim(cur.raw_body).empty() || !cur.desc.empty())) {
                flush();
            }
            in_pass = true;
            cur.desc = trim(t.substr(7));
        } else if (starts_with(t, "//!HOOK")) {
            if (in_pass && !trim(cur.raw_body).empty()) {
                flush();
            }
            in_pass = true;
            cur.hook = trim(t.substr(7));
        } else if (starts_with(t, "//!BIND")) {
            in_pass = true;
            std::string b = trim(t.substr(7));
            if (!b.empty()) cur.binds.push_back(b);
        } else if (starts_with(t, "//!SAVE")) {
            in_pass = true;
            cur.save = trim(t.substr(7));
            has_save = true;
        } else if (starts_with(t, "//!WIDTH")) {
            in_pass = true;
            cur.width_expr = trim(t.substr(8));
        } else if (starts_with(t, "//!HEIGHT")) {
            in_pass = true;
            cur.height_expr = trim(t.substr(9));
        } else if (starts_with(t, "//!WHEN")) {
            in_pass = true;
            cur.when_expr = trim(t.substr(7));
        } else if (starts_with(t, "//!COMPONENTS")) {
            in_pass = true;
            cur.components = std::max(1, std::min(4, std::atoi(trim(t.substr(13)).c_str())));
        } else {
            if (in_pass) {
                cur.raw_body += line;
                cur.raw_body.push_back('\n');
            }
        }
    }
    flush();

    for (size_t i = 0; i < passes.size(); ++i) {
        if (passes[i].desc.empty()) {
            passes[i].desc = shader_name + "_pass_" + std::to_string(i);
        }
    }
    return passes;
}

std::string transpile_pass_to_gles3(const ShaderPass& pass) {
    std::unordered_set<std::string> emitted;
    std::vector<std::string> bind_names;

    auto add_bind = [&](const std::string& name) {
        if (name.empty() || emitted.count(name)) return;
        emitted.insert(name);
        bind_names.push_back(name);
    };

    for (const auto& b : pass.binds) {
        add_bind(b);
    }
    /* Upstream Anime4K passes occasionally call MAIN_texOff/HOOKED_tex without repeating both binds. */
    add_bind("HOOKED");
    add_bind("MAIN");

    std::ostringstream out;
    out << "#version 300 es\n";
    out << "// Transpiled for Android OpenGL ES 3.00 from upstream bloc97/Anime4K\n";
    out << "// Source commit: " << kUpstreamCommit << "\n";
    out << "// Pass: " << pass.desc << "\n";
    out << "precision highp float;\n";
    out << "precision highp int;\n\n";
    out << "in vec2 vTexCoord;\n";
    out << "out vec4 fragColor;\n\n";

    for (const auto& name : bind_names) {
        out << "uniform sampler2D u_tex_" << name << ";\n";
        out << "uniform vec2 u_size_" << name << ";\n";
        out << "uniform vec2 u_pt_" << name << ";\n";
        out << "#define " << name << "_pos vTexCoord\n";
        out << "#define " << name << "_size u_size_" << name << "\n";
        out << "#define " << name << "_pt u_pt_" << name << "\n";
        out << "#define " << name << "_tex(pos) texture(u_tex_" << name << ", (pos))\n";
        out << "#define " << name << "_texOff(off) texture(u_tex_" << name
            << ", vTexCoord + vec2(off) * u_pt_" << name << ")\n\n";
    }

    /* Emit original upstream GLSL algorithm verbatim */
    out << "// --- BEGIN UPSTREAM ANIME4K GLSL ---\n";
    out << pass.raw_body;
    out << "\n// --- END UPSTREAM ANIME4K GLSL ---\n\n";
    out << "void main() {\n";
    out << "    fragColor = hook();\n";
    out << "}\n";
    return out.str();
}

double eval_rpn_expr(const std::string& expr,
                     const std::unordered_map<std::string, TexDim>& dims,
                     double fallback) {
    if (trim(expr).empty()) return fallback;
    std::istringstream iss(expr);
    std::string tok;
    std::vector<double> st;

    while (iss >> tok) {
        if (is_numeric(tok)) {
            st.push_back(std::strtod(tok.c_str(), nullptr));
        } else if (tok == "+" || tok == "-" || tok == "*" || tok == "/" ||
                   tok == "<" || tok == ">" || tok == "=") {
            if (st.size() < 2) return fallback;
            double b = st.back(); st.pop_back();
            double a = st.back(); st.pop_back();
            if (tok == "+") st.push_back(a + b);
            else if (tok == "-") st.push_back(a - b);
            else if (tok == "*") st.push_back(a * b);
            else if (tok == "/") st.push_back(std::abs(b) > 1e-9 ? a / b : 0.0);
            else if (tok == "<") st.push_back(a < b ? 1.0 : 0.0);
            else if (tok == ">") st.push_back(a > b ? 1.0 : 0.0);
            else if (tok == "=") st.push_back(std::abs(a - b) < 1e-6 ? 1.0 : 0.0);
        } else if (tok == "!") {
            if (st.empty()) return fallback;
            double a = st.back(); st.pop_back();
            st.push_back(std::abs(a) < 1e-6 ? 1.0 : 0.0);
        } else {
            bool ok = false;
            double val = lookup_dim_token(tok, dims, &ok);
            if (!ok) return fallback;
            st.push_back(val);
        }
    }

    return st.empty() ? fallback : st.back();
}

bool should_run_pass(const ShaderPass& pass,
                     const std::unordered_map<std::string, TexDim>& dims) {
    if (trim(pass.when_expr).empty()) return true;
    return eval_rpn_expr(pass.when_expr, dims, 0.0) > 0.5;
}

const std::vector<BuiltinShaderEntry>& get_builtin_shaders() {
#if defined(SMART2K_HAS_EMBEDDED_ANIME4K)
    static const std::vector<BuiltinShaderEntry> kList = {
        {"Restore/Anime4K_Clamp_Highlights.glsl", kA4K_Clamp_Highlights},
        {"Restore/Anime4K_Restore_CNN_M.glsl", kA4K_Restore_CNN_M},
        {"Restore/Anime4K_Restore_CNN_S.glsl", kA4K_Restore_CNN_S},
        {"Upscale/Anime4K_Upscale_CNN_x2_M.glsl", kA4K_Upscale_CNN_x2_M},
        {"Upscale/Anime4K_Upscale_CNN_x2_S.glsl", kA4K_Upscale_CNN_x2_S},
        {"Upscale/Anime4K_AutoDownscalePre_x2.glsl", kA4K_AutoDownscalePre_x2},
        {"Upscale/Anime4K_AutoDownscalePre_x4.glsl", kA4K_AutoDownscalePre_x4},
        {"Upscale+Denoise/Anime4K_Upscale_Denoise_CNN_x2_M.glsl", kA4K_Upscale_Denoise_CNN_x2_M},
        {"Denoise/Anime4K_Denoise_Bilateral_Mean.glsl", kA4K_Denoise_Bilateral_Mean},
    };
#else
    static const std::vector<BuiltinShaderEntry> kList;
#endif
    return kList;
}

const char* find_builtin_shader(const char* relative_name) {
    if (!relative_name) return nullptr;
    for (const auto& entry : get_builtin_shaders()) {
        if (std::string(entry.name) == relative_name) {
            return entry.source;
        }
    }
    return nullptr;
}

#if defined(__ANDROID__) || defined(SMART2K_ENABLE_GLES)

namespace {

const char* kQuadVert = R"(#version 300 es
precision highp float;
const vec2 kPos[4] = vec2[4](
    vec2(-1.0, -1.0), vec2(1.0, -1.0),
    vec2(-1.0,  1.0), vec2(1.0,  1.0)
);
const vec2 kUv[4] = vec2[4](
    vec2(0.0, 0.0), vec2(1.0, 0.0),
    vec2(0.0, 1.0), vec2(1.0, 1.0)
);
out vec2 vTexCoord;
void main() {
    vTexCoord = kUv[gl_VertexID];
    gl_Position = vec4(kPos[gl_VertexID], 0.0, 1.0);
}
)";

GLuint compile_gl_shader(GLenum type, const char* src, const std::string& label, std::string& err) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        err = "Shader compile failed [" + label + "]: " + log;
        A4K_LOGE("%s", err.c_str());
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint link_gl_program(const char* fs_src, const std::string& label, std::string& err) {
    GLuint vs = compile_gl_shader(GL_VERTEX_SHADER, kQuadVert, label + "_vs", err);
    if (!vs) return 0;
    GLuint fs = compile_gl_shader(GL_FRAGMENT_SHADER, fs_src, label + "_fs", err);
    if (!fs) {
        glDeleteShader(vs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(prog, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        err = "Program link failed [" + label + "]: " + log;
        A4K_LOGE("%s", err.c_str());
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

}  // namespace

Anime4KPipeline::~Anime4KPipeline() {
    release();
}

bool Anime4KPipeline::check_fp16_support() {
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major >= 3 && minor >= 2) return true;

    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; ++i) {
        const char* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (ext && (std::string(ext) == "GL_EXT_color_buffer_float" ||
                    std::string(ext) == "GL_EXT_color_buffer_half_float")) {
            return true;
        }
    }
    return false;
}

bool Anime4KPipeline::load_shader_source(const char* rel_path, const std::string& src) {
    auto parsed = parse_mpv_shader(src, rel_path);
    if (parsed.empty()) {
        last_error_ = std::string("No passes parsed from ") + rel_path;
        return false;
    }
    for (auto& p : parsed) {
        GLuint prog = link_gl_program(p.gles3_source.c_str(), p.desc, last_error_);
        if (!prog) return false;
        passes_.push_back({std::move(p), prog});
    }
    return true;
}

bool Anime4KPipeline::init(Profile profile, bool enable_denoise) {
    release();
    profile_ = profile;
    if (profile == Profile::OFF) {
        return true;
    }

    supports_fp16_fbo_ = check_fp16_support();
    if (!supports_fp16_fbo_) {
        last_error_ = "GPU lacks GL_RGBA16F render target support required by Anime4K CNN passes.";
        A4K_LOGE("%s", last_error_.c_str());
        return false;
    }

    std::vector<const char*> chain;
    chain.push_back("Restore/Anime4K_Clamp_Highlights.glsl");
    if (enable_denoise && profile != Profile::MODE_C_DENOISE) {
        chain.push_back("Denoise/Anime4K_Denoise_Bilateral_Mean.glsl");
    }

    if (profile == Profile::FAST) {
        chain.push_back("Upscale/Anime4K_Upscale_CNN_x2_S.glsl");
        chain.push_back("Upscale/Anime4K_AutoDownscalePre_x2.glsl");
        chain.push_back("Upscale/Anime4K_AutoDownscalePre_x4.glsl");
    } else if (profile == Profile::STABLE_MODE_A) {
        /* Official Anime4K Mode A (Fast) from upstream GLSL_Mac_Linux_Low-end template. */
        chain.push_back("Restore/Anime4K_Restore_CNN_M.glsl");
        chain.push_back("Upscale/Anime4K_Upscale_CNN_x2_M.glsl");
        chain.push_back("Upscale/Anime4K_AutoDownscalePre_x2.glsl");
        chain.push_back("Upscale/Anime4K_AutoDownscalePre_x4.glsl");
        chain.push_back("Upscale/Anime4K_Upscale_CNN_x2_S.glsl");
    } else if (profile == Profile::MODE_C_DENOISE) {
        /* Official Anime4K Mode C (Fast). */
        chain.push_back("Upscale+Denoise/Anime4K_Upscale_Denoise_CNN_x2_M.glsl");
        chain.push_back("Upscale/Anime4K_AutoDownscalePre_x2.glsl");
        chain.push_back("Upscale/Anime4K_AutoDownscalePre_x4.glsl");
        chain.push_back("Upscale/Anime4K_Upscale_CNN_x2_S.glsl");
    }

    for (const char* name : chain) {
        const char* src = find_builtin_shader(name);
        if (!src) {
            last_error_ = std::string("Missing embedded upstream shader: ") + name;
            A4K_LOGE("%s", last_error_.c_str());
            release();
            return false;
        }
        if (!load_shader_source(name, src)) {
            release();
            return false;
        }
    }

    glGenVertexArrays(1, &vao_);
    ready_ = true;
    A4K_LOGI("Initialized Anime4K profile=%d passes=%zu commit=%s",
             static_cast<int>(profile), passes_.size(), kUpstreamCommit);
    return true;
}

Anime4KPipeline::FboSlot& Anime4KPipeline::get_or_alloc_fbo(const std::string& name, int w, int h, bool fp16) {
    FboSlot& slot = fbos_[name];
    if (slot.fbo && slot.tex && slot.w == w && slot.h == h && slot.fp16 == fp16) {
        return slot;
    }
    if (slot.fbo) glDeleteFramebuffers(1, &slot.fbo);
    if (slot.tex) glDeleteTextures(1, &slot.tex);

    glGenTextures(1, &slot.tex);
    glBindTexture(GL_TEXTURE_2D, slot.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, fp16 ? GL_RGBA16F : GL_RGBA8, w, h, 0,
                 GL_RGBA, fp16 ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, nullptr);

    glGenFramebuffers(1, &slot.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, slot.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, slot.tex, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    slot.w = w;
    slot.h = h;
    slot.fp16 = fp16;
    return slot;
}

uint32_t Anime4KPipeline::process(uint32_t input_tex, int in_w, int in_h, int out_w, int out_h) {
    if (!ready_ || !input_tex || in_w <= 0 || in_h <= 0 || out_w <= 0 || out_h <= 0) {
        return 0;
    }

    GLint max_tex = 4096;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);

    std::unordered_map<std::string, uint32_t> tex_map;
    std::unordered_map<std::string, TexDim> dims;

    tex_map["NATIVE"] = input_tex;
    dims["NATIVE"] = {in_w, in_h};
    tex_map["MAIN"] = input_tex;
    dims["MAIN"] = {in_w, in_h};
    tex_map["HOOKED"] = input_tex;
    dims["HOOKED"] = {in_w, in_h};
    dims["OUTPUT"] = {out_w, out_h};

    uint32_t main_tex = input_tex;
    int main_ping = 0;

    glBindVertexArray(vao_);

    for (const auto& cp : passes_) {
        const auto& p = cp.meta;
        tex_map["HOOKED"] = main_tex;
        dims["HOOKED"] = dims["MAIN"];

        if (!should_run_pass(p, dims)) {
            continue;
        }

        int tw = static_cast<int>(std::llround(eval_rpn_expr(p.width_expr, dims, dims["MAIN"].w)));
        int th = static_cast<int>(std::llround(eval_rpn_expr(p.height_expr, dims, dims["MAIN"].h)));
        tw = std::max(1, std::min(tw, static_cast<int>(max_tex)));
        th = std::max(1, std::min(th, static_cast<int>(max_tex)));

        bool save_is_main = (p.save == "MAIN" || p.save == p.hook || p.save.empty());
        std::unordered_set<std::string> unique_binds(p.binds.begin(), p.binds.end());
        unique_binds.insert("HOOKED");
        unique_binds.insert("MAIN");

        std::string slot_key;
        if (save_is_main) {
            slot_key = (main_ping == 0 ? "__MAIN_A__" : "__MAIN_B__");
        } else {
            bool reads_self = (unique_binds.count(p.save) > 0 && tex_map.count(p.save) > 0);
            if (reads_self) {
                uint32_t current_self_tex = tex_map[p.save];
                std::string key_a = p.save + "__A__";
                std::string key_b = p.save + "__B__";
                bool a_is_current = (fbos_.count(key_a) && fbos_[key_a].tex == current_self_tex);
                slot_key = a_is_current ? key_b : key_a;
            } else {
                slot_key = p.save + "__A__";
            }
        }

        /* Intermediate CNN/feature maps MUST remain signed FP16 so CReLU negative channels survive. */
        FboSlot& dst = get_or_alloc_fbo(slot_key, tw, th, true);

        glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
        glViewport(0, 0, tw, th);
        glUseProgram(cp.program);

        int unit = 0;
        for (const auto& bname : unique_binds) {
            auto it = tex_map.find(bname);
            uint32_t btex = (it != tex_map.end()) ? it->second : main_tex;
            auto dit = dims.find(bname);
            TexDim bd = (dit != dims.end()) ? dit->second : dims["MAIN"];

            glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
            glBindTexture(GL_TEXTURE_2D, btex);

            GLint loc_t = glGetUniformLocation(cp.program, ("u_tex_" + bname).c_str());
            if (loc_t >= 0) glUniform1i(loc_t, unit);
            GLint loc_s = glGetUniformLocation(cp.program, ("u_size_" + bname).c_str());
            if (loc_s >= 0) glUniform2f(loc_s, static_cast<float>(bd.w), static_cast<float>(bd.h));
            GLint loc_p = glGetUniformLocation(cp.program, ("u_pt_" + bname).c_str());
            if (loc_p >= 0) glUniform2f(loc_p, 1.0f / std::max(1, bd.w), 1.0f / std::max(1, bd.h));
            ++unit;
        }

        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        if (save_is_main) {
            main_tex = dst.tex;
            tex_map["MAIN"] = dst.tex;
            dims["MAIN"] = {tw, th};
            main_ping ^= 1;
        } else {
            tex_map[p.save] = dst.tex;
            dims[p.save] = {tw, th};
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return main_tex;
}

void Anime4KPipeline::free_fbos() {
    for (auto& kv : fbos_) {
        if (kv.second.fbo) glDeleteFramebuffers(1, &kv.second.fbo);
        if (kv.second.tex) glDeleteTextures(1, &kv.second.tex);
    }
    fbos_.clear();
}

void Anime4KPipeline::release() {
    for (auto& cp : passes_) {
        if (cp.program) glDeleteProgram(cp.program);
    }
    passes_.clear();
    free_fbos();
    if (vao_) {
        glDeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
    ready_ = false;
}

#endif  // GLES

}  // namespace anime4k
}  // namespace smart2k
