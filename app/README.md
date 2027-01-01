# Smart2K Player — Android App (`app/`)

Kotlin frontend yahan baad mein add hoga (Phase 10 ke baad, per project plan).

## Future Kotlin JNI Binding (`com.smart2k.player.nativecore.Smart2KCoreBridge`)

```kotlin
package com.smart2k.player.nativecore

object Smart2KCoreBridge {
    init {
        System.loadLibrary("smart2k_core")
    }

    external fun setSettings(
        renderMode: Int,    // 0=OFF, 1=SMOOTH_2K, 2=QUALITY_2K, 3=AUTO
        upscaleType: Int,   // 0=HUMANS_CGI, 1=ANIMATION
        upscalePower: Int,  // 0=SMOOTH..5=ULTRAFORCE
        upscaleOn: Boolean
    )

    // Returns IntArray(9): [lowres, render_w, render_h, use_hardware, threads, film_grain, use_anime4k, use_cas, use_tflite]
    external fun optimize(
        codec: Int,
        width: Int,
        height: Int,
        currentFps: Float,
        thermalState: Int
    ): IntArray

    external fun optimizeByCodecName(
        codecName: String,
        width: Int,
        height: Int,
        is10Bit: Boolean,
        currentFps: Float,
        targetFps: Float,
        thermalState: Int,
        aiFrameMs: Float
    ): IntArray

    external fun detectCodec(codecName: String): Int
    external fun resetRuntime()
    external fun getVersion(): String
}
```
