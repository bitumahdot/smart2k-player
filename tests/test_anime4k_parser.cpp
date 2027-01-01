#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>

#include "../native/upscale/anime4k/anime4k_pipeline.h"
#include "../native/upscale/cas/cas_engine.h"
#include "../native/upscale/tflite/tflite_engine.h"

namespace fs = std::filesystem;

static std::string read_file(const fs::path& p) {
    std::ifstream ifs(p);
    assert(ifs.is_open());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

int main(int argc, char** argv) {
    fs::path glsl_root = (argc > 1) ? fs::path(argv[1])
                                    : fs::path("native/upscale/anime4k/upstream/glsl");
    assert(fs::exists(glsl_root) && fs::is_directory(glsl_root));

    int file_count = 0;
    int pass_count = 0;

    for (const auto& entry : fs::recursive_directory_iterator(glsl_root)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".glsl") continue;
        std::string src = read_file(entry.path());
        auto passes = smart2k::anime4k::parse_mpv_shader(src, entry.path().filename().string());
        assert(!passes.empty());
        for (const auto& p : passes) {
            assert(p.gles3_source.find("#version 300 es") != std::string::npos);
            assert(p.gles3_source.find("fragColor = hook();") != std::string::npos);
            assert(p.gles3_source.find(smart2k::anime4k::kUpstreamCommit) != std::string::npos);
            pass_count++;
        }
        file_count++;
    }

    assert(file_count == 49);
    std::printf("[PASS] Parsed & transpiled all %d upstream Anime4K GLSL files (%d passes)\n",
                file_count, pass_count);

    /* Verify RPN evaluator on real Anime4K directives */
    std::unordered_map<std::string, smart2k::anime4k::TexDim> dims;
    dims["MAIN"] = {1280, 720};
    dims["NATIVE"] = {1280, 720};
    dims["OUTPUT"] = {2560, 1440};
    assert(smart2k::anime4k::eval_rpn_expr("MAIN.w 2 *", dims, 0.0) == 2560.0);
    assert(smart2k::anime4k::eval_rpn_expr("HOOKED.h 2 /", dims, 0.0) == 360.0);

    smart2k::anime4k::ShaderPass up_cond;
    up_cond.when_expr = "OUTPUT.w MAIN.w / 1.200 > OUTPUT.h MAIN.h / 1.200 > *";
    assert(smart2k::anime4k::should_run_pass(up_cond, dims) == true);
    dims["OUTPUT"] = {1280, 720};
    assert(smart2k::anime4k::should_run_pass(up_cond, dims) == false);
    std::printf("[PASS] Anime4K RPN WIDTH/HEIGHT/WHEN evaluator verified\n");

    /* Verify AMD FidelityFX CAS scaling area limit */
    assert(smart2k::cas::cas_supports_scaling(1920, 1080, 2560, 1440) == true);
    assert(smart2k::cas::cas_supports_scaling(1280, 720, 2560, 1440) == true);
    assert(smart2k::cas::cas_supports_scaling(640, 360, 2560, 1440) == false);
    std::printf("[PASS] AMD CAS scaling limit verified\n");

    /* Verify TFLite AI resolution rules and honest missing-model handling */
    assert(smart2k::tflite_ai::is_resolution_allowed_for_ai(1280, 720) == true);
    assert(smart2k::tflite_ai::is_resolution_allowed_for_ai(1920, 1080) == true);
    assert(smart2k::tflite_ai::is_resolution_allowed_for_ai(3840, 2160) == false);
    assert(smart2k::tflite_ai::is_resolution_allowed_for_ai(2560, 1440) == false);
    assert(smart2k::tflite_ai::is_resolution_allowed_for_ai(854, 480) == false);

    smart2k::tflite_ai::TFLiteEngine engine;
    smart2k::tflite_ai::Config cfg;
    cfg.model_path = "/nonexistent/smart2k_missing_model.tflite";
    auto st = engine.init(cfg);
    assert(st == smart2k::tflite_ai::Status::ERR_MODEL_NOT_FOUND);
    assert(!engine.is_ready());
    std::printf("[PASS] TFLite resolution guardrails & honest missing-model reporting verified\n");
    std::printf("ALL UPSCALE TESTS PASSED.\n");
    return 0;
}
