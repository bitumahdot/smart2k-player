package com.smart2k.player.engine

import android.content.Context
import android.os.Build
import android.os.PowerManager
import android.util.Log
import android.view.SurfaceHolder
import com.smart2k.player.nativecore.Smart2KCoreBridge
import `is`.xyz.mpv.MPVLib

/**
 * Pure-Kotlin Smart2K Engine orchestrating:
 * 1) Real 2K Surface Supersampling (SurfaceHolder.setFixedSize -> forces mpv OUTPUT.w/h to 2K so
 *    upstream Anime4K_Upscale_CNN_x2_* actually executes even on 1080p video!).
 * 2) Real Render Profiles (scale, cscale, dscale, deband, sigmoid, tone-mapping, rgba16f FBO).
 * 3) Real Upscale Shaders (original bloc97/Anime4K + AMD FidelityFX CAS + Before/After SplitCompare).
 * 4) Live 2s thermal + FPS hysteresis powered by libsmart2k_core.so.
 */
class Smart2KEngine(
  private val context: Context,
  val prefs: Smart2KPrefs,
  private val shaders: ShaderLibrary,
) {
  companion object {
    private const val TAG = "Smart2KEngine"
    private const val CAS_LIGHT = "Smart2K_CAS_Light.glsl"
    private const val CAS_BALANCED = "Smart2K_CAS_Balanced.glsl"
    private const val CAS_STRONG = "Smart2K_CAS_Strong.glsl"
    private const val SPLIT_CAPTURE = "Smart2K_SplitCompare_Capture.glsl"
    private const val SPLIT_APPLY = "Smart2K_SplitCompare_Apply.glsl"
  }

  enum class RenderMode(val nativeId: Int, val label: String, val subtitle: String) {
    OFF(Smart2KCoreBridge.RENDER_OFF, "Off", "Original bilinear"),
    SMOOTH_2K(Smart2KCoreBridge.RENDER_SMOOTH_2K, "Smooth 2K", "Spline36 • cool"),
    QUALITY_2K(Smart2KCoreBridge.RENDER_QUALITY_2K, "Quality 2K", "Lanczos • HDR"),
    AUTO(Smart2KCoreBridge.RENDER_AUTO, "Auto", "Thermal + FPS"),
  }

  enum class SurfaceScale(val label: String, val targetW: Int, val targetH: Int) {
    NATIVE("Native", 0, 0),
    // 2320/1920 = 1.208 > 1.200 so upstream Anime4K_Upscale_CNN_x2_* activates even at 1.5K!
    RES_1_5K("1.5K", 2320, 1304),
    RES_2K("2K", 2560, 1440),
  }

  enum class ToneMapOption(val mpvValue: String, val label: String) {
    BT2390("bt.2390", "BT.2390"),
    HABLE("hable", "Hable"),
    MOBIUS("mobius", "Mobius"),
    CLIP("clip", "Clip"),
  }

  enum class UpscaleType(val nativeId: Int, val label: String, val subtitle: String) {
    HUMANS_CGI(Smart2KCoreBridge.UPSCALE_HUMANS_CGI, "Humans / CGI", "Natural + AMD CAS"),
    ANIMATION(Smart2KCoreBridge.UPSCALE_ANIMATION, "Animation", "Original Anime4K"),
  }

  enum class UpscalePower(val nativeId: Int, val label: String, val badge: String) {
    SMOOTH(Smart2KCoreBridge.POWER_SMOOTH, "Smooth", "CAS Light"),
    FAST(Smart2KCoreBridge.POWER_FAST, "Fast", "A4K-S / CAS"),
    STABLE(Smart2KCoreBridge.POWER_STABLE, "Stable", "Mode A"),
    HIGH(Smart2KCoreBridge.POWER_HIGH, "High", "A4K + CAS"),
    EXTREME(Smart2KCoreBridge.POWER_EXTREME, "Extreme", "A+A / Lanczos"),
    ULTRAFORCE(Smart2KCoreBridge.POWER_ULTRAFORCE, "UltraForce", "L + CAS+"),
  }

  data class Diagnostics(
    val srcRes: String = "—",
    val surfaceRes: String = "Native",
    val codec: String = "—",
    val hwdec: String = "—",
    val threads: Int = 0,
    val fps: Float = 0f,
    val containerFps: Float = 0f,
    val droppedFrames: Int = 0,
    val thermal: Int = 0,
    val effectiveRender: RenderMode = RenderMode.OFF,
    val scaler: String = "bilinear",
    val toneMap: String = "bt.2390",
    val deband: Boolean = false,
    val shaderCount: Int = 0,
    val pipelineLabel: String = "Off",
    val splitCompare: Boolean = false,
    val note: String = "",
  )

  @Volatile
  var diagnostics: Diagnostics = Diagnostics()
    private set

  private var lastSurfaceW = 0
  private var lastSurfaceH = 0
  private var autoInSmooth = false
  private var autoLowTicks = 0
  private var autoHighTicks = 0

  fun getThermalStatus(): Int {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return 0
    val pm = context.getSystemService(Context.POWER_SERVICE) as? PowerManager
    return (pm?.currentThermalStatus ?: 0).coerceIn(0, 4)
  }

  fun parseRenderMode() = parseEnum(prefs.renderMode, RenderMode.QUALITY_2K)
  fun parseSurfaceScale() = parseEnum(prefs.surfaceScale, SurfaceScale.RES_2K)
  fun parseToneMap() = ToneMapOption.entries.find { it.mpvValue == prefs.toneMapping } ?: ToneMapOption.BT2390
  fun parseUpscaleType() = parseEnum(prefs.upscaleType, UpscaleType.ANIMATION)
  fun parseUpscalePower() = parseEnum(prefs.upscalePower, UpscalePower.STABLE)

  fun applyPreInitOptions() {
    shaders.initialize()
    syncNativeSettings()
    autoInSmooth = false
    autoLowTicks = 0
    autoHighTicks = 0
    if (Smart2KCoreBridge.isLoaded) {
      runCatching { Smart2KCoreBridge.resetRuntime() }
    }

    val shaderCacheDir = java.io.File(context.cacheDir, "mpv_shader_cache").apply { mkdirs() }
    // Legacy 'gpu' OpenGL ES backend + rgba16f so Anime4K CNN CReLU channels preserve negative values.
    setMpv("vo", "gpu", true)
    setMpv("gpu-api", "opengl", true)
    setMpv("fbo-format", "rgba16f", true)
    setMpv("gpu-shader-cache-dir", shaderCacheDir.absolutePath, true)
    setMpv("opengl-pbo", "yes", true)
    setMpv("opengl-early-flush", "no", true)
    setMpv("vd-lavc-dr", "yes", true)
    setMpv("vd-lavc-film-grain", "no", true)
    setMpv("hwdec", "mediacodec,mediacodec-copy,no", true)
    setMpv("hwdec-codecs", "all", true)
    setMpv("demuxer-max-bytes", "${64 * 1024 * 1024}", true)
    setMpv("demuxer-max-back-bytes", "${64 * 1024 * 1024}", true)
    setMpv("keep-open", "yes", true)

    val initial = if (parseRenderMode() == RenderMode.AUTO) RenderMode.QUALITY_2K else parseRenderMode()
    applyRenderProfile(initial, parseToneMap(), true)
  }

  private fun syncNativeSettings() {
    if (!Smart2KCoreBridge.isLoaded) return
    runCatching {
      Smart2KCoreBridge.setSettings(
        renderMode = parseRenderMode().nativeId,
        upscaleType = parseUpscaleType().nativeId,
        upscalePower = parseUpscalePower().nativeId,
        upscaleOn = prefs.upscaleOn,
      )
    }
  }

  private fun setMpv(name: String, value: String, isInit: Boolean) {
    runCatching {
      if (isInit) MPVLib.setOptionString(name, value) else MPVLib.setPropertyString(name, value)
    }.onFailure {
      Log.w(TAG, "mpv set $name=$value failed", it)
    }
  }

  private fun applyRenderProfile(mode: RenderMode, toneMap: ToneMapOption, isInit: Boolean) {
    when (mode) {
      RenderMode.OFF -> {
        setMpv("scale", "bilinear", isInit)
        setMpv("cscale", "bilinear", isInit)
        setMpv("dscale", "bilinear", isInit)
        setMpv("scale-antiring", "0.0", isInit)
        setMpv("dither-depth", "no", isInit)
        setMpv("correct-downscaling", "no", isInit)
        setMpv("linear-downscaling", "no", isInit)
        setMpv("sigmoid-upscaling", "no", isInit)
        setMpv("deband", "no", isInit)
        setMpv("tone-mapping", "clip", isInit)
        setMpv("hdr-compute-peak", "no", isInit)
      }
      RenderMode.SMOOTH_2K -> {
        setMpv("scale", "spline36", isInit)
        setMpv("cscale", "bilinear", isInit)
        setMpv("dscale", "mitchell", isInit)
        setMpv("scale-antiring", "0.5", isInit)
        setMpv("dither-depth", "8", isInit)
        setMpv("correct-downscaling", "yes", isInit)
        setMpv("linear-downscaling", "no", isInit)
        setMpv("sigmoid-upscaling", "no", isInit)
        setMpv("deband", "no", isInit)
        setMpv("tone-mapping", toneMap.mpvValue, isInit)
        setMpv("hdr-compute-peak", "no", isInit)
      }
      RenderMode.QUALITY_2K, RenderMode.AUTO -> {
        setMpv("scale", "ewa_lanczossharp", isInit)
        setMpv("cscale", "ewa_lanczos", isInit)
        setMpv("dscale", "catmull_rom", isInit)
        setMpv("scale-antiring", "0.7", isInit)
        setMpv("dither-depth", "auto", isInit)
        setMpv("correct-downscaling", "yes", isInit)
        setMpv("linear-downscaling", "yes", isInit)
        setMpv("sigmoid-upscaling", "yes", isInit)
        setMpv("deband", "yes", isInit)
        setMpv("deband-iterations", "2", isInit)
        setMpv("deband-threshold", "48", isInit)
        setMpv("deband-range", "16", isInit)
        setMpv("tone-mapping", toneMap.mpvValue, isInit)
        setMpv("hdr-compute-peak", "yes", isInit)
      }
    }
  }

  /**
   * Applies TRUE 2K supersampling via SurfaceHolder.setFixedSize() while preserving video aspect ratio.
   * Forcing the EGL framebuffer to 2560x1440 (or 2320x1304 for 1.5K) means:
   * - mpv renders true 1.5K/2K output (hardware-downsampled cleanly to the 1080p panel)
   * - Anime4K_Upscale_CNN_x2_* triggers on 1080p videos (2320/1920 = 1.21 > 1.20, 2560/1920 = 1.33 > 1.20!)
   */
  private fun updateSurfaceSupersampling(
    holder: SurfaceHolder?,
    requestedMode: RenderMode,
    effectiveMode: RenderMode,
    upscaleOn: Boolean,
    srcW: Int,
    srcH: Int,
  ): String {
    if (holder == null) return "—"
    val scalePref = parseSurfaceScale()
    val longEdge = maxOf(srcW, srcH)
    val shortEdge = minOf(srcW, srcH)
    val isLowRes = srcW > 0 && srcH > 0 && longEdge < 1100 && shortEdge < 650

    if (effectiveMode == RenderMode.OFF || scalePref == SurfaceScale.NATIVE ||
      srcW <= 0 || srcH <= 0 || (isLowRes && !upscaleOn)
    ) {
      if (lastSurfaceW != 0 || lastSurfaceH != 0) {
        holder.setSizeFromLayout()
        lastSurfaceW = 0
        lastSurfaceH = 0
      }
      return "Native"
    }

    // In AUTO thermal fallback (Smooth 2K), step 2K down to 1.5K to cut pixel fill load ~18%.
    val activeScale = if (requestedMode == RenderMode.AUTO &&
      effectiveMode == RenderMode.SMOOTH_2K &&
      scalePref == SurfaceScale.RES_2K
    ) {
      SurfaceScale.RES_1_5K
    } else {
      scalePref
    }

    val boxW = if (srcH > srcW) activeScale.targetH else activeScale.targetW
    val boxH = if (srcH > srcW) activeScale.targetW else activeScale.targetH
    val sx = boxW.toDouble() / srcW.toDouble()
    val sy = boxH.toDouble() / srcH.toDouble()
    val fit = minOf(sx, sy)
    val outW = ((srcW * fit).toInt() and 1.inv()).coerceAtLeast(2)
    val outH = ((srcH * fit).toInt() and 1.inv()).coerceAtLeast(2)

    if (outW != lastSurfaceW || outH != lastSurfaceH) {
      holder.setFixedSize(outW, outH)
      lastSurfaceW = outW
      lastSurfaceH = outH
      Log.d(TAG, "Surface supersampling set to ${outW}x$outH for source ${srcW}x$srcH")
    }
    return "${outW}x$outH"
  }

  private fun buildShaderChain(
    type: UpscaleType,
    power: UpscalePower,
    is4k: Boolean,
    splitCompare: Boolean,
  ): Pair<List<String>, String> {
    if (!shaders.initialize()) return emptyList<String>() to "Shaders missing"
    val core = mutableListOf<String>()
    fun add(name: String) {
      shaders.pathOf(name)?.let { core.add(it) }
    }

    val label = if (is4k) {
      add(CAS_LIGHT)
      "CAS Light (4K safe)"
    } else if (type == UpscaleType.HUMANS_CGI) {
      when (power) {
        UpscalePower.SMOOTH -> { add(CAS_LIGHT); "AMD CAS Light" }
        UpscalePower.FAST -> { add(CAS_BALANCED); "AMD CAS Balanced" }
        UpscalePower.STABLE -> { add(CAS_BALANCED); "AMD CAS + Deband" }
        UpscalePower.HIGH -> { add(CAS_STRONG); "AMD CAS Strong" }
        UpscalePower.EXTREME -> { add(CAS_STRONG); "CAS Strong + Lanczos (no AI)" }
        UpscalePower.ULTRAFORCE -> {
          add("Anime4K_Clamp_Highlights.glsl")
          add(CAS_STRONG)
          "De-Ring + CAS Strong"
        }
      }
    } else {
      // Original upstream bloc97/Anime4K pipeline
      when (power) {
        UpscalePower.SMOOTH -> { add(CAS_LIGHT); "AMD CAS Light" }
        UpscalePower.FAST -> {
          add("Anime4K_Clamp_Highlights.glsl")
          add("Anime4K_Restore_CNN_S.glsl")
          add("Anime4K_Upscale_CNN_x2_S.glsl")
          add("Anime4K_AutoDownscalePre_x2.glsl")
          "Anime4K Fast (S)"
        }
        UpscalePower.STABLE -> {
          add("Anime4K_Clamp_Highlights.glsl")
          add("Anime4K_Restore_CNN_M.glsl")
          add("Anime4K_Upscale_CNN_x2_M.glsl")
          add("Anime4K_AutoDownscalePre_x2.glsl")
          add("Anime4K_Upscale_CNN_x2_S.glsl")
          "Anime4K Mode A (M)"
        }
        UpscalePower.HIGH -> {
          add("Anime4K_Clamp_Highlights.glsl")
          add("Anime4K_Restore_CNN_M.glsl")
          add("Anime4K_Upscale_CNN_x2_M.glsl")
          add("Anime4K_AutoDownscalePre_x2.glsl")
          add("Anime4K_Upscale_CNN_x2_S.glsl")
          add(CAS_BALANCED)
          "Anime4K M + AMD CAS"
        }
        UpscalePower.EXTREME -> {
          add("Anime4K_Clamp_Highlights.glsl")
          add("Anime4K_Restore_CNN_M.glsl")
          add("Anime4K_Upscale_CNN_x2_M.glsl")
          add("Anime4K_AutoDownscalePre_x2.glsl")
          add("Anime4K_Restore_CNN_S.glsl")
          add("Anime4K_Upscale_CNN_x2_S.glsl")
          "Anime4K A+A (no AI)"
        }
        UpscalePower.ULTRAFORCE -> {
          add("Anime4K_Clamp_Highlights.glsl")
          add("Anime4K_Restore_CNN_L.glsl")
          add("Anime4K_Upscale_CNN_x2_M.glsl")
          add("Anime4K_AutoDownscalePre_x2.glsl")
          add("Anime4K_Upscale_CNN_x2_S.glsl")
          add(CAS_STRONG)
          "Anime4K L + CAS Strong"
        }
      }
    }

    if (splitCompare && core.isNotEmpty()) {
      val wrapped = mutableListOf<String>()
      shaders.pathOf(SPLIT_CAPTURE)?.let { wrapped.add(it) }
      wrapped.addAll(core)
      shaders.pathOf(SPLIT_APPLY)?.let { wrapped.add(it) }
      return wrapped to "$label [SPLIT]"
    }
    return core to label
  }

  private fun setShaderChain(paths: List<String>) {
    runCatching {
      if (paths.isEmpty()) {
        MPVLib.command("change-list", "glsl-shaders", "clr", "")
      } else {
        MPVLib.command("change-list", "glsl-shaders", "set", paths.joinToString(":"))
      }
    }
  }

  /**
   * Full optimization pass — safe to call on file load, setting changes, AND every 2s telemetry tick.
   * When telemetryOnly=true, skips redundant shader reloads if mode didn't change (prevents stutter!).
   */
  fun apply(
    holder: SurfaceHolder?,
    showOsd: Boolean = false,
    telemetryOnly: Boolean = false,
  ): Diagnostics {
    val renderOpt = parseRenderMode()
    val toneOpt = parseToneMap()
    val typeOpt = parseUpscaleType()
    val powerOpt = parseUpscalePower()
    val upscaleOn = prefs.upscaleOn
    val splitCompare = prefs.splitCompare && upscaleOn
    val thermal = getThermalStatus()

    val codecName = runCatching {
      MPVLib.getPropertyString("video-codec") ?: MPVLib.getPropertyString("video-format") ?: ""
    }.getOrDefault("")
    val srcW = runCatching { MPVLib.getPropertyInt("video-params/w") ?: MPVLib.getPropertyInt("width") ?: 0 }.getOrDefault(0)
    val srcH = runCatching { MPVLib.getPropertyInt("video-params/h") ?: MPVLib.getPropertyInt("height") ?: 0 }.getOrDefault(0)
    val pixFmt = runCatching { MPVLib.getPropertyString("video-params/pixelformat") ?: "" }.getOrDefault("")
    val is10Bit = pixFmt.contains("10") || pixFmt.contains("p010", ignoreCase = true)
    val containerFps = runCatching { (MPVLib.getPropertyDouble("container-fps") ?: 30.0).toFloat() }.getOrDefault(30f)
    val currentFps = runCatching { (MPVLib.getPropertyDouble("estimated-vf-fps") ?: containerFps.toDouble()).toFloat() }.getOrDefault(containerFps)
    val dropped = runCatching { MPVLib.getPropertyInt("frame-drop-count") ?: 0 }.getOrDefault(0)
    val is4k = srcW >= 3200 || srcH >= 1800

    val decision = if (Smart2KCoreBridge.isLoaded && srcW > 0 && srcH > 0) {
      syncNativeSettings()
      Smart2KCoreBridge.Decision.fromArray(
        Smart2KCoreBridge.optimizeByCodecName(
          codecName = codecName,
          width = srcW,
          height = srcH,
          is10Bit = is10Bit,
          currentFps = currentFps,
          targetFps = containerFps,
          thermalState = thermal,
          aiFrameMs = 0f,
        ),
      )
    } else null

    val effectiveRender = when (renderOpt) {
      RenderMode.AUTO -> {
        val fpsKnown = currentFps > 0.5f && containerFps > 1f
        val fpsFloor = containerFps * 0.85f
        val fpsRecover = containerFps * 0.96f
        val underPressure = thermal >= 2 || (fpsKnown && currentFps < fpsFloor)
        val healthy = thermal <= 1 && (!fpsKnown || currentFps >= fpsRecover)
        val prevSmooth = autoInSmooth

        if (thermal >= 3) {
          // Immediate thermal protection under severe/critical heat.
          autoInSmooth = true
          autoLowTicks = 2
          autoHighTicks = 0
        } else if (underPressure) {
          autoLowTicks++
          autoHighTicks = 0
          if (autoLowTicks >= 2) autoInSmooth = true
        } else if (healthy) {
          autoHighTicks++
          autoLowTicks = 0
          if (autoHighTicks >= 5) autoInSmooth = false
        }

        val mode = if (autoInSmooth) RenderMode.SMOOTH_2K else RenderMode.QUALITY_2K
        if (telemetryOnly && autoInSmooth == prevSmooth) {
          val hwNow = runCatching { MPVLib.getPropertyString("hwdec-current") ?: "sw" }.getOrDefault("sw")
          diagnostics = diagnostics.copy(
            srcRes = if (srcW > 0) "${srcW}x$srcH" else "—",
            codec = codecName.ifBlank { "—" },
            hwdec = hwNow,
            fps = currentFps,
            containerFps = containerFps,
            droppedFrames = dropped,
            thermal = thermal,
          )
          return diagnostics
        }
        mode
      }
      else -> {
        if (telemetryOnly) {
          val hwNow = runCatching { MPVLib.getPropertyString("hwdec-current") ?: "sw" }.getOrDefault("sw")
          diagnostics = diagnostics.copy(
            srcRes = if (srcW > 0) "${srcW}x$srcH" else "—",
            codec = codecName.ifBlank { "—" },
            hwdec = hwNow,
            fps = currentFps,
            containerFps = containerFps,
            droppedFrames = dropped,
            thermal = thermal,
          )
          return diagnostics
        }
        renderOpt
      }
    }

    // 1. Apply decoder policy (AV1 = dav1d software up to 8 threads, film grain off).
    if (decision != null) {
      if (decision.useHardware) {
        setMpv("hwdec", "mediacodec,mediacodec-copy,no", false)
      } else {
        setMpv("hwdec", "no", false)
        if (decision.threads > 0) {
          runCatching { MPVLib.setPropertyInt("vd-lavc-threads", decision.threads.coerceIn(1, 8)) }
        }
      }
      setMpv("vd-lavc-film-grain", if (decision.filmGrain) "cpu" else "no", false)
    }

    // 2. Apply Render Mode + HDR tone-mapping profile.
    applyRenderProfile(effectiveRender, toneOpt, false)
    if (upscaleOn && typeOpt == UpscaleType.HUMANS_CGI && powerOpt >= UpscalePower.STABLE) {
      setMpv("deband", "yes", false)
    }
    if (upscaleOn && typeOpt == UpscaleType.HUMANS_CGI && powerOpt >= UpscalePower.EXTREME) {
      setMpv("scale", "ewa_lanczossharp", false)
      setMpv("cscale", "ewa_lanczos", false)
      setMpv("sigmoid-upscaling", "yes", false)
    }
    if (upscaleOn && typeOpt == UpscaleType.ANIMATION && powerOpt == UpscalePower.ULTRAFORCE) {
      setMpv("deband", "yes", false)
    }

    // 3. Apply TRUE 2K SurfaceHolder supersampling.
    val surfaceRes = updateSurfaceSupersampling(holder, renderOpt, effectiveRender, upscaleOn, srcW, srcH)

    // 4. Apply Upscale shader chain (Anime4K + AMD CAS + optional SplitCompare).
    val (chain, pipeLabel) = if (upscaleOn) {
      buildShaderChain(typeOpt, powerOpt, is4k, splitCompare)
    } else {
      emptyList<String>() to "Upscale Off"
    }
    setShaderChain(chain)

    val hwCurrent = runCatching { MPVLib.getPropertyString("hwdec-current") ?: (if (decision?.useHardware == true) "hw" else "sw") }.getOrDefault("auto")
    val activeScale = runCatching { MPVLib.getPropertyString("scale") ?: "bilinear" }.getOrDefault("bilinear")
    val activeTone = runCatching { MPVLib.getPropertyString("tone-mapping") ?: toneOpt.mpvValue }.getOrDefault(toneOpt.mpvValue)
    val activeDeband = runCatching { MPVLib.getPropertyString("deband") == "yes" }.getOrDefault(false)

    val note = when {
      splitCompare -> "LEFT: Enhanced • RIGHT: Original"
      upscaleOn && (powerOpt == UpscalePower.EXTREME || powerOpt == UpscalePower.ULTRAFORCE) ->
        "Max GLSL shader mode (no .tflite weights bundled)"
      is4k && upscaleOn -> "4K safe mode: light CAS active to protect FPS"
      !upscaleOn -> "Pure 2K render mode active (shaders off)"
      else -> ""
    }

    diagnostics = Diagnostics(
      srcRes = if (srcW > 0 && srcH > 0) "${srcW}x$srcH" else "—",
      surfaceRes = surfaceRes,
      codec = codecName.ifBlank { "—" },
      hwdec = hwCurrent.ifBlank { "sw" },
      threads = decision?.threads ?: 0,
      fps = currentFps,
      containerFps = containerFps,
      droppedFrames = dropped,
      thermal = thermal,
      effectiveRender = effectiveRender,
      scaler = activeScale,
      toneMap = activeTone,
      deband = activeDeband,
      shaderCount = chain.size,
      pipelineLabel = pipeLabel,
      splitCompare = splitCompare,
      note = note,
    )

    if (showOsd) {
      val msg = buildString {
        append("Smart2K: ${effectiveRender.label} ($surfaceRes • $activeScale)")
        if (upscaleOn) append(" | $pipeLabel")
      }
      runCatching { MPVLib.command("show-text", msg, "2500") }
    }
    return diagnostics
  }

  private inline fun <reified T : Enum<T>> parseEnum(value: String, fallback: T): T =
    try {
      enumValueOf<T>(value)
    } catch (_: IllegalArgumentException) {
      fallback
    }
}
