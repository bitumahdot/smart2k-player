#ifdef __ANDROID__
#include <jni.h>
#include "../smart2k.h"

/*
 * JNI bridge for future Kotlin frontend (com.smart2k.player.nativecore.Smart2KCoreBridge).
 * Compiled into libsmart2k_core.so only when SMART2K_BUILD_JNI=ON, keeping the core C API
 * completely independent of Android UI for VLC/mpv reuse.
 */

static jintArray pack_config(JNIEnv *env, const Smart2KConfig *cfg) {
    jint vals[9];
    vals[0] = cfg->lowres;
    vals[1] = cfg->render_w;
    vals[2] = cfg->render_h;
    vals[3] = cfg->use_hardware;
    vals[4] = cfg->threads;
    vals[5] = cfg->film_grain;
    vals[6] = cfg->use_anime4k;
    vals[7] = cfg->use_cas;
    vals[8] = cfg->use_tflite;

    jintArray out = (*env)->NewIntArray(env, 9);
    if (!out) return NULL;
    (*env)->SetIntArrayRegion(env, out, 0, 9, vals);
    return out;
}

JNIEXPORT void JNICALL
Java_com_smart2k_player_nativecore_Smart2KCoreBridge_setSettings(
        JNIEnv *env, jclass clazz,
        jint render_mode, jint upscale_type, jint upscale_power, jboolean upscale_on) {
    (void)env;
    (void)clazz;
    Smart2KSettings s;
    s.render_mode = (RenderMode)render_mode;
    s.upscale_type = (UpscaleType)upscale_type;
    s.upscale_power = (UpscalePower)upscale_power;
    s.upscale_on = (upscale_on == JNI_TRUE) ? 1 : 0;
    smart2k_set_settings(&s);
}

JNIEXPORT jintArray JNICALL
Java_com_smart2k_player_nativecore_Smart2KCoreBridge_optimize(
        JNIEnv *env, jclass clazz,
        jint codec, jint width, jint height, jfloat current_fps, jint thermal_state) {
    (void)clazz;
    Smart2KConfig cfg = smart2k_optimize((int)codec, (int)width, (int)height,
                                         (float)current_fps, (int)thermal_state);
    return pack_config(env, &cfg);
}

JNIEXPORT jintArray JNICALL
Java_com_smart2k_player_nativecore_Smart2KCoreBridge_optimizeByCodecName(
        JNIEnv *env, jclass clazz,
        jstring codec_name, jint width, jint height, jboolean is_10bit,
        jfloat current_fps, jfloat target_fps, jint thermal_state, jfloat ai_frame_ms) {
    (void)clazz;
    const char *cname = codec_name ? (*env)->GetStringUTFChars(env, codec_name, NULL) : NULL;
    Smart2KCodec codec = smart2k_detect_codec(cname);
    if (cname) (*env)->ReleaseStringUTFChars(env, codec_name, cname);

    Smart2KVideoInfo video = {0};
    video.codec = codec;
    video.width = (int)width;
    video.height = (int)height;
    video.is_10bit = (is_10bit == JNI_TRUE) ? 1 : 0;
    video.source_fps = (target_fps > 1.0f) ? (float)target_fps : 30.0f;

    Smart2KTelemetry tel = {0};
    tel.current_fps = (float)current_fps;
    tel.target_fps = video.source_fps;
    tel.thermal_state = (int)thermal_state;
    tel.ai_frame_ms = (float)ai_frame_ms;
    tel.available_cpu_cores = SMART2K_MAX_DAV1D_THREADS;

    Smart2KConfig cfg = smart2k_optimize_ex(&video, &tel, NULL);
    return pack_config(env, &cfg);
}

JNIEXPORT jint JNICALL
Java_com_smart2k_player_nativecore_Smart2KCoreBridge_detectCodec(
        JNIEnv *env, jclass clazz, jstring codec_name) {
    (void)clazz;
    if (!codec_name) return (jint)SMART2K_CODEC_UNKNOWN;
    const char *cname = (*env)->GetStringUTFChars(env, codec_name, NULL);
    Smart2KCodec c = smart2k_detect_codec(cname);
    (*env)->ReleaseStringUTFChars(env, codec_name, cname);
    return (jint)c;
}

JNIEXPORT void JNICALL
Java_com_smart2k_player_nativecore_Smart2KCoreBridge_resetRuntime(
        JNIEnv *env, jclass clazz) {
    (void)env;
    (void)clazz;
    smart2k_reset_runtime();
}

JNIEXPORT jstring JNICALL
Java_com_smart2k_player_nativecore_Smart2KCoreBridge_getVersion(
        JNIEnv *env, jclass clazz) {
    (void)clazz;
    return (*env)->NewStringUTF(env, smart2k_version());
}
#endif /* __ANDROID__ */
