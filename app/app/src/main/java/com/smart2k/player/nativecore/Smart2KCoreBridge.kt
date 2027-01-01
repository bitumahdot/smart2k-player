package com.smart2k.player.nativecore

/**
 * Exact JNI binding matching libsmart2k_core.so exported symbols:
 * Java_com_smart2k_player_nativecore_Smart2KCoreBridge_*
 */
object Smart2KCoreBridge {
  const val RENDER_OFF = 0
  const val RENDER_SMOOTH_2K = 1
  const val RENDER_QUALITY_2K = 2
  const val RENDER_AUTO = 3

  const val UPSCALE_HUMANS_CGI = 0
  const val UPSCALE_ANIMATION = 1

  const val POWER_SMOOTH = 0
  const val POWER_FAST = 1
  const val POWER_STABLE = 2
  const val POWER_HIGH = 3
  const val POWER_EXTREME = 4
  const val POWER_ULTRAFORCE = 5

  val isLoaded: Boolean = try {
    System.loadLibrary("smart2k_core")
    true
  } catch (_: UnsatisfiedLinkError) {
    false
  }

  data class Decision(
    val lowres: Int,
    val renderW: Int,
    val renderH: Int,
    val useHardware: Boolean,
    val threads: Int,
    val filmGrain: Boolean,
    val useAnime4K: Boolean,
    val useCas: Boolean,
    val useTflite: Boolean,
  ) {
    companion object {
      fun fromArray(arr: IntArray): Decision = Decision(
        lowres = arr.getOrElse(0) { 0 },
        renderW = arr.getOrElse(1) { 0 },
        renderH = arr.getOrElse(2) { 0 },
        useHardware = arr.getOrElse(3) { 1 } != 0,
        threads = arr.getOrElse(4) { 0 },
        filmGrain = arr.getOrElse(5) { 0 } != 0,
        useAnime4K = arr.getOrElse(6) { 0 } != 0,
        useCas = arr.getOrElse(7) { 0 } != 0,
        useTflite = arr.getOrElse(8) { 0 } != 0,
      )
    }
  }

  external fun setSettings(
    renderMode: Int,
    upscaleType: Int,
    upscalePower: Int,
    upscaleOn: Boolean,
  )

  external fun optimize(
    codec: Int,
    width: Int,
    height: Int,
    currentFps: Float,
    thermalState: Int,
  ): IntArray

  external fun optimizeByCodecName(
    codecName: String,
    width: Int,
    height: Int,
    is10Bit: Boolean,
    currentFps: Float,
    targetFps: Float,
    thermalState: Int,
    aiFrameMs: Float,
  ): IntArray

  external fun detectCodec(codecName: String): Int
  external fun resetRuntime()
  external fun getVersion(): String

  fun safeVersion(): String =
    if (isLoaded) runCatching { getVersion() }.getOrDefault("err") else "missing"
}
