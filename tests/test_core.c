#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../native/core/smart2k.h"

static void test_codec_detection(void) {
    assert(smart2k_detect_codec("video/hevc") == SMART2K_CODEC_HEVC);
    assert(smart2k_detect_codec("hev1.2.4.L150.B0") == SMART2K_CODEC_HEVC);
    assert(smart2k_detect_codec("h265") == SMART2K_CODEC_HEVC);
    assert(smart2k_detect_codec("video/avc") == SMART2K_CODEC_H264);
    assert(smart2k_detect_codec("H.264") == SMART2K_CODEC_H264);
    assert(smart2k_detect_codec("video/av01") == SMART2K_CODEC_AV1);
    assert(smart2k_detect_codec("libdav1d") == SMART2K_CODEC_AV1);
    assert(smart2k_detect_codec("vp9") == SMART2K_CODEC_VP9);
    assert(smart2k_detect_codec("vp08") == SMART2K_CODEC_VP8);

    assert(smart2k_detect_audio_codec("audio/eac3") == SMART2K_AUDIO_EAC3);
    assert(smart2k_detect_audio_codec("ec-3") == SMART2K_AUDIO_EAC3);
    assert(smart2k_detect_audio_codec("truehd") == SMART2K_AUDIO_TRUEHD);
    assert(smart2k_detect_audio_codec("mlp") == SMART2K_AUDIO_TRUEHD);
    printf("[PASS] codec detection (HEVC, H.264, AV1, VP9, VP8, E-AC-3, TrueHD)\n");
}

static void test_av1_dav1d_policy(void) {
    smart2k_reset_runtime();
    Smart2KSettings s = {RENDER_QUALITY_2K, UPSCALE_ANIMATION, POWER_FAST, 0};
    smart2k_set_settings(&s);

    Smart2KConfig cfg = smart2k_optimize(SMART2K_CODEC_AV1, 1920, 1080, 30.0f, SMART2K_THERMAL_NONE);
    assert(cfg.use_hardware == 0); /* NEVER claim HW AV1 on Snapdragon 695 */
    assert(cfg.threads >= 1 && cfg.threads <= 8);
    assert(cfg.film_grain == 0);   /* Film grain synthesis off by default */

    /* Verify HW eligible codecs use MediaCodec and do NOT assume lowres=1 on HW */
    Smart2KSettings sm = {RENDER_SMOOTH_2K, UPSCALE_HUMANS_CGI, POWER_SMOOTH, 0};
    smart2k_set_settings(&sm);
    Smart2KVideoInfo v = {SMART2K_CODEC_HEVC, 3840, 2160, 1, 1, 1, 24.0f};
    Smart2KTelemetry t = {24.0f, 24.0f, SMART2K_THERMAL_NONE, 0.0f, 8};
    Smart2KDiagnostics d = {0};
    Smart2KConfig hevc_cfg = smart2k_optimize_ex(&v, &t, &d);
    assert(hevc_cfg.use_hardware == 1);
    assert(hevc_cfg.lowres == 0);
    assert(d.lowres_hw_caveat == 1);
    assert(hevc_cfg.render_w == 2560 && hevc_cfg.render_h == 1440);
    printf("[PASS] AV1 dav1d policy + HEVC 10-bit lowres HW caveat\n");
}

static void test_resolution_and_aspect_ratio(void) {
    smart2k_reset_runtime();
    Smart2KSettings s = {RENDER_QUALITY_2K, UPSCALE_HUMANS_CGI, POWER_SMOOTH, 0};
    smart2k_set_settings(&s);

    Smart2KConfig c144 = smart2k_optimize(SMART2K_CODEC_H264, 256, 144, 30.0f, 0);
    assert(c144.render_w == 256 && c144.render_h == 144);

    Smart2KConfig c480 = smart2k_optimize(SMART2K_CODEC_H264, 854, 480, 30.0f, 0);
    assert(c480.render_w == 854 && c480.render_h == 480);

    Smart2KConfig c720_off = smart2k_optimize(SMART2K_CODEC_VP9, 1280, 720, 30.0f, 0);
    assert(c720_off.render_w == 1280 && c720_off.render_h == 720);

    s.upscale_on = 1;
    smart2k_set_settings(&s);
    Smart2KConfig c720_on = smart2k_optimize(SMART2K_CODEC_VP9, 1280, 720, 30.0f, 0);
    assert(c720_on.render_w == 2560 && c720_on.render_h == 1440);

    Smart2KConfig c1080 = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c1080.render_w == 2560 && c1080.render_h == 1440);

    Smart2KConfig c1440 = smart2k_optimize(SMART2K_CODEC_HEVC, 2560, 1440, 30.0f, 0);
    assert(c1440.render_w == 2560 && c1440.render_h == 1440);

    Smart2KConfig c4k = smart2k_optimize(SMART2K_CODEC_VP8, 3840, 2160, 30.0f, 0);
    assert(c4k.render_w == 2560 && c4k.render_h == 1440);

    /* Ultrawide 2.4:1 must preserve aspect ratio (no stretching) */
    Smart2KConfig cuw = smart2k_optimize(SMART2K_CODEC_HEVC, 3840, 1600, 30.0f, 0);
    assert(cuw.render_w == 2560 && cuw.render_h == 1066);

    /* RENDER_OFF keeps original resolution */
    s.render_mode = RENDER_OFF;
    smart2k_set_settings(&s);
    Smart2KConfig coff = smart2k_optimize(SMART2K_CODEC_HEVC, 3840, 2160, 30.0f, 0);
    assert(coff.render_w == 3840 && coff.render_h == 2160);
    printf("[PASS] resolution rules & aspect ratio preservation\n");
}

static void test_auto_hysteresis(void) {
    smart2k_reset_runtime();
    Smart2KSettings s = {RENDER_AUTO, UPSCALE_HUMANS_CGI, POWER_SMOOTH, 0};
    smart2k_set_settings(&s);

    Smart2KVideoInfo v = {SMART2K_CODEC_HEVC, 3840, 2160, 1, 0, 0, 30.0f};
    Smart2KTelemetry t = {30.0f, 30.0f, SMART2K_THERMAL_NONE, 0.0f, 8};
    Smart2KDiagnostics d = {0};

    smart2k_optimize_ex(&v, &t, &d);
    assert(d.effective_render_mode == RENDER_QUALITY_2K);

    /* Single dropped frame should NOT flap immediately (hysteresis). */
    t.current_fps = 20.0f;
    smart2k_optimize_ex(&v, &t, &d);
    assert(d.effective_render_mode == RENDER_QUALITY_2K);

    /* Sustained drop triggers Smooth 2K. */
    for (int i = 0; i < 6; ++i) {
        smart2k_optimize_ex(&v, &t, &d);
    }
    assert(d.effective_render_mode == RENDER_SMOOTH_2K);

    /* Single good frame should NOT jump back immediately. */
    t.current_fps = 30.0f;
    smart2k_optimize_ex(&v, &t, &d);
    assert(d.effective_render_mode == RENDER_SMOOTH_2K);

    /* Sustained stability restores Quality 2K. */
    for (int i = 0; i < 16; ++i) {
        smart2k_optimize_ex(&v, &t, &d);
    }
    assert(d.effective_render_mode == RENDER_QUALITY_2K);

    /* Severe thermal forces immediate Smooth 2K. */
    t.thermal_state = SMART2K_THERMAL_SEVERE;
    smart2k_optimize_ex(&v, &t, &d);
    assert(d.effective_render_mode == RENDER_SMOOTH_2K);
    printf("[PASS] AUTO render mode thermal + FPS hysteresis\n");
}

static void test_upscale_modes_and_ai_restriction(void) {
    smart2k_reset_runtime();
    Smart2KSettings s = {RENDER_QUALITY_2K, UPSCALE_ANIMATION, POWER_ULTRAFORCE, 0};
    smart2k_set_settings(&s);

    /* When Upscale OFF, everything must be off. */
    Smart2KConfig off = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(off.use_anime4k == 0 && off.use_cas == 0 && off.use_tflite == 0);

    /* ANIMATION + 6 levels on 1080p */
    s.upscale_on = 1;
    s.upscale_type = UPSCALE_ANIMATION;

    s.upscale_power = POWER_SMOOTH; smart2k_set_settings(&s);
    Smart2KConfig c = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c.use_cas == 1 && c.use_anime4k == 0 && c.use_tflite == 0);

    s.upscale_power = POWER_FAST; smart2k_set_settings(&s);
    c = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c.use_anime4k == 1 && c.use_cas == 0 && c.use_tflite == 0);

    s.upscale_power = POWER_STABLE; smart2k_set_settings(&s);
    c = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c.use_anime4k == 1 && c.use_cas == 0 && c.use_tflite == 0);

    s.upscale_power = POWER_HIGH; smart2k_set_settings(&s);
    c = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c.use_anime4k == 1 && c.use_cas == 1 && c.use_tflite == 0);

    s.upscale_power = POWER_EXTREME; smart2k_set_settings(&s);
    c = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c.use_tflite == 1 && c.use_anime4k == 0);

    s.upscale_power = POWER_ULTRAFORCE; smart2k_set_settings(&s);
    c = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c.use_anime4k == 1 && c.use_cas == 1 && c.use_tflite == 1);

    /* AI MUST NEVER run on 4K or <=480p or 1440p */
    c = smart2k_optimize(SMART2K_CODEC_HEVC, 3840, 2160, 30.0f, 0);
    assert(c.use_tflite == 0);
    c = smart2k_optimize(SMART2K_CODEC_HEVC, 2560, 1440, 30.0f, 0);
    assert(c.use_tflite == 0);
    c = smart2k_optimize(SMART2K_CODEC_H264, 854, 480, 30.0f, 0);
    assert(c.use_tflite == 0);

    /* AI allowed on 720p */
    c = smart2k_optimize(SMART2K_CODEC_H264, 1280, 720, 30.0f, 0);
    assert(c.use_tflite == 1);

    /* HUMANS_CGI avoids aggressive Anime4K */
    s.upscale_type = UPSCALE_HUMANS_CGI;
    s.upscale_power = POWER_ULTRAFORCE;
    smart2k_set_settings(&s);
    c = smart2k_optimize(SMART2K_CODEC_H264, 1920, 1080, 30.0f, 0);
    assert(c.use_anime4k == 0 && c.use_cas == 1 && c.use_tflite == 1);

    /* Frame-budget overshoot auto-disables AI */
    Smart2KVideoInfo v = {SMART2K_CODEC_H264, 1920, 1080, 0, 0, 0, 30.0f};
    Smart2KTelemetry tel = {30.0f, 30.0f, SMART2K_THERMAL_NONE, 45.0f, 8};
    Smart2KDiagnostics diag = {0};
    c = smart2k_optimize_ex(&v, &tel, &diag);
    assert(c.use_tflite == 0 && diag.ai_throttled == 1);

    printf("[PASS] upscale modes, HUMANS_CGI vs ANIMATION, 4K AI block, budget throttle\n");
}

int main(void) {
    test_codec_detection();
    test_av1_dav1d_policy();
    test_resolution_and_aspect_ratio();
    test_auto_hysteresis();
    test_upscale_modes_and_ai_restriction();
    printf("ALL CORE TESTS PASSED.\n");
    return 0;
}
