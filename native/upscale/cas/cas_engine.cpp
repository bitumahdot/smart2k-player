#include "cas_engine.h"

#include <GLES3/gl3.h>
#include <algorithm>

#include "cas_shader_embedded.h"

#ifdef __ANDROID__
#  include <android/log.h>
#  define CAS_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "Smart2KCAS", __VA_ARGS__)
#else
#  include <cstdio>
#  define CAS_LOGE(...) do { std::fprintf(stderr, "[CAS ERR] " __VA_ARGS__); std::fputc('\n', stderr); } while (0)
#endif

namespace smart2k {
namespace cas {

namespace {
const char* kCasVert = R"(#version 300 es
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

GLuint compile(GLenum type, const char* src, std::string& err) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        err = log;
        CAS_LOGE("CAS shader compile failed: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
}  // namespace

CasEngine::~CasEngine() {
    release();
}

bool CasEngine::init() {
    if (ready_) return true;
    GLuint vs = compile(GL_VERTEX_SHADER, kCasVert, last_error_);
    if (!vs) return false;
    GLuint fs = compile(GL_FRAGMENT_SHADER, kS2KCasFragShader, last_error_);
    if (!fs) {
        glDeleteShader(vs);
        return false;
    }
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(program_, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        last_error_ = log;
        CAS_LOGE("CAS link failed: %s", log);
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }

    glGenVertexArrays(1, &vao_);
    ready_ = true;
    return true;
}

bool CasEngine::ensure_fbo(int w, int h) {
    if (fbo_ && tex_ && fbo_w_ == w && fbo_h_ == h) return true;
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (tex_) glDeleteTextures(1, &tex_);

    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex_, 0);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
        last_error_ = "CAS FBO incomplete";
        return false;
    }
    fbo_w_ = w;
    fbo_h_ = h;
    return true;
}

uint32_t CasEngine::process(uint32_t input_tex, int in_w, int in_h, int out_w, int out_h, float sharpness) {
    if (!ready_ || !input_tex || in_w <= 0 || in_h <= 0 || out_w <= 0 || out_h <= 0) return 0;
    if (!ensure_fbo(out_w, out_h)) return 0;

    int no_scaling = (in_w == out_w && in_h == out_h) ? 1 : 0;
    if (!no_scaling && !cas_supports_scaling(in_w, in_h, out_w, out_h)) {
        no_scaling = 1; /* Fall back to non-scaling sharpen if area > 4x limit. */
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, out_w, out_h);
    glUseProgram(program_);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, input_tex);
    glUniform1i(glGetUniformLocation(program_, "uSourceTex"), 0);
    glUniform2f(glGetUniformLocation(program_, "uInputSize"),
                static_cast<float>(in_w), static_cast<float>(in_h));
    glUniform2f(glGetUniformLocation(program_, "uOutputSize"),
                static_cast<float>(out_w), static_cast<float>(out_h));
    glUniform1f(glGetUniformLocation(program_, "uSharpness"),
                std::max(0.0f, std::min(1.0f, sharpness)));
    glUniform1i(glGetUniformLocation(program_, "uNoScaling"), no_scaling);

    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return tex_;
}

void CasEngine::release() {
    if (fbo_) { glDeleteFramebuffers(1, &fbo_); fbo_ = 0; }
    if (tex_) { glDeleteTextures(1, &tex_); tex_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (program_) { glDeleteProgram(program_); program_ = 0; }
    fbo_w_ = 0;
    fbo_h_ = 0;
    ready_ = false;
}

}  // namespace cas
}  // namespace smart2k
