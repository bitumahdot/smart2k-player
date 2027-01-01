package com.smart2k.player.ui

import android.content.res.ColorStateList
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.core.content.ContextCompat
import com.google.android.material.bottomsheet.BottomSheetDialogFragment
import com.google.android.material.button.MaterialButton
import com.google.android.material.card.MaterialCardView
import com.smart2k.player.R
import com.smart2k.player.databinding.SheetSmart2kBinding
import com.smart2k.player.engine.Smart2KEngine
import com.smart2k.player.engine.Smart2KEngine.RenderMode
import com.smart2k.player.engine.Smart2KEngine.SurfaceScale
import com.smart2k.player.engine.Smart2KEngine.ToneMapOption
import com.smart2k.player.engine.Smart2KEngine.UpscalePower
import com.smart2k.player.engine.Smart2KEngine.UpscaleType
import java.util.Locale

class Smart2KBottomSheet : BottomSheetDialogFragment() {

  interface Host {
    fun smart2KEngine(): Smart2KEngine
    fun applySmart2KNow(showOsd: Boolean)
  }

  private var _binding: SheetSmart2kBinding? = null
  private val binding get() = _binding!!
  private var isBindingUi = false

  override fun onCreateView(
    inflater: LayoutInflater,
    container: ViewGroup?,
    savedInstanceState: Bundle?,
  ): View {
    _binding = SheetSmart2kBinding.inflate(inflater, container, false)
    return binding.root
  }

  override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
    super.onViewCreated(view, savedInstanceState)
    val host = activity as? Host ?: return
    val engine = host.smart2KEngine()

    binding.btnCloseSheet.setOnClickListener { dismiss() }

    // Render mode 2x2 cards
    binding.cardRenderOff.setOnClickListener {
      engine.prefs.renderMode = RenderMode.OFF.name
      host.applySmart2KNow(true)
      syncUi(engine)
    }
    binding.cardRenderSmooth.setOnClickListener {
      engine.prefs.renderMode = RenderMode.SMOOTH_2K.name
      host.applySmart2KNow(true)
      syncUi(engine)
    }
    binding.cardRenderQuality.setOnClickListener {
      engine.prefs.renderMode = RenderMode.QUALITY_2K.name
      host.applySmart2KNow(true)
      syncUi(engine)
    }
    binding.cardRenderAuto.setOnClickListener {
      engine.prefs.renderMode = RenderMode.AUTO.name
      host.applySmart2KNow(true)
      syncUi(engine)
    }

    // Surface supersampling toggle group
    binding.toggleSurfaceScale.addOnButtonCheckedListener { _, checkedId, isChecked ->
      if (isBindingUi || !isChecked) return@addOnButtonCheckedListener
      engine.prefs.surfaceScale = when (checkedId) {
        R.id.btnScaleNative -> SurfaceScale.NATIVE.name
        R.id.btnScale15K -> SurfaceScale.RES_1_5K.name
        else -> SurfaceScale.RES_2K.name
      }
      host.applySmart2KNow(true)
      syncUi(engine)
    }

    // HDR10 tone-mapping toggle group
    binding.toggleToneMap.addOnButtonCheckedListener { _, checkedId, isChecked ->
      if (isBindingUi || !isChecked) return@addOnButtonCheckedListener
      engine.prefs.toneMapping = when (checkedId) {
        R.id.btnToneHable -> ToneMapOption.HABLE.mpvValue
        R.id.btnToneMobius -> ToneMapOption.MOBIUS.mpvValue
        R.id.btnToneClip -> ToneMapOption.CLIP.mpvValue
        else -> ToneMapOption.BT2390.mpvValue
      }
      host.applySmart2KNow(true)
      syncUi(engine)
    }

    // Upscale master switch
    binding.switchUpscale.setOnCheckedChangeListener { _, isChecked ->
      if (isBindingUi) return@setOnCheckedChangeListener
      engine.prefs.upscaleOn = isChecked
      if (!isChecked) {
        engine.prefs.splitCompare = false
      }
      host.applySmart2KNow(true)
      syncUi(engine)
    }

    // Content type cards
    binding.cardTypeHumans.setOnClickListener {
      engine.prefs.upscaleType = UpscaleType.HUMANS_CGI.name
      host.applySmart2KNow(true)
      syncUi(engine)
    }
    binding.cardTypeAnimation.setOnClickListener {
      engine.prefs.upscaleType = UpscaleType.ANIMATION.name
      host.applySmart2KNow(true)
      syncUi(engine)
    }

    // Upscale power 2x3 grid
    val powerBindings = listOf(
      binding.cardPowerSmooth to UpscalePower.SMOOTH,
      binding.cardPowerFast to UpscalePower.FAST,
      binding.cardPowerStable to UpscalePower.STABLE,
      binding.cardPowerHigh to UpscalePower.HIGH,
      binding.cardPowerExtreme to UpscalePower.EXTREME,
      binding.cardPowerUltraForce to UpscalePower.ULTRAFORCE,
    )
    for ((card, power) in powerBindings) {
      card.setOnClickListener {
        engine.prefs.upscalePower = power.name
        host.applySmart2KNow(true)
        syncUi(engine)
      }
    }

    // Split Compare switch
    binding.switchSplitCompare.setOnCheckedChangeListener { _, isChecked ->
      if (isBindingUi) return@setOnCheckedChangeListener
      if (isChecked && !engine.prefs.upscaleOn) {
        engine.prefs.upscaleOn = true
      }
      engine.prefs.splitCompare = isChecked
      host.applySmart2KNow(true)
      syncUi(engine)
    }

    syncUi(engine)
  }

  fun refreshDiagnostics(d: Smart2KEngine.Diagnostics) {
    val b = _binding ?: return
    val thermalLabel = when (d.thermal) {
      0 -> "T0 Cool"
      1 -> "T1 Light"
      2 -> "T2 Warm"
      3 -> "T3 Severe"
      else -> "T4 Critical"
    }
    val fpsLine = if (d.containerFps > 0f) {
      String.format(Locale.US, "%.1f / %.1f fps (drop %d)", d.fps, d.containerFps, d.droppedFrames)
    } else {
      String.format(Locale.US, "%.1f fps (drop %d)", d.fps, d.droppedFrames)
    }
    val thrInfo = if (d.threads > 0) " • ${d.threads}T" else ""
    b.tvDiagBody.text = buildString {
      appendLine("Res     : ${d.srcRes} -> ${d.surfaceRes}")
      appendLine("Decoder : ${d.codec} (${d.hwdec}$thrInfo)")
      appendLine("Perf    : $fpsLine | $thermalLabel")
      appendLine("Render  : ${d.effectiveRender.label} | ${d.scaler} | ${d.toneMap}")
      appendLine("Deband  : ${if (d.deband) "ON" else "OFF"} | Shaders: ${d.shaderCount}")
      append("Active  : ${d.pipelineLabel}")
    }
    if (d.note.isNotBlank()) {
      b.tvDiagNote.visibility = View.VISIBLE
      b.tvDiagNote.text = d.note
    } else {
      b.tvDiagNote.visibility = View.GONE
    }
  }

  private fun syncUi(engine: Smart2KEngine) {
    val b = _binding ?: return
    isBindingUi = true
    try {
      val render = engine.parseRenderMode()
      val scale = engine.parseSurfaceScale()
      val tone = engine.parseToneMap()
      val type = engine.parseUpscaleType()
      val power = engine.parseUpscalePower()
      val upscaleOn = engine.prefs.upscaleOn

      styleCard(b.cardRenderOff, b.tvRenderOffTitle, render == RenderMode.OFF, isEmerald = false)
      styleCard(b.cardRenderSmooth, b.tvRenderSmoothTitle, render == RenderMode.SMOOTH_2K, isEmerald = false)
      styleCard(b.cardRenderQuality, b.tvRenderQualityTitle, render == RenderMode.QUALITY_2K, isEmerald = false)
      styleCard(b.cardRenderAuto, b.tvRenderAutoTitle, render == RenderMode.AUTO, isEmerald = false)

      val scaleId = when (scale) {
        SurfaceScale.NATIVE -> R.id.btnScaleNative
        SurfaceScale.RES_1_5K -> R.id.btnScale15K
        SurfaceScale.RES_2K -> R.id.btnScale2K
      }
      b.toggleSurfaceScale.check(scaleId)
      styleSegButtons(
        listOf(b.btnScaleNative, b.btnScale15K, b.btnScale2K),
        scaleId,
        isEmerald = false,
      )

      val toneId = when (tone) {
        ToneMapOption.BT2390 -> R.id.btnToneBt2390
        ToneMapOption.HABLE -> R.id.btnToneHable
        ToneMapOption.MOBIUS -> R.id.btnToneMobius
        ToneMapOption.CLIP -> R.id.btnToneClip
      }
      b.toggleToneMap.check(toneId)
      styleSegButtons(
        listOf(b.btnToneBt2390, b.btnToneHable, b.btnToneMobius, b.btnToneClip),
        toneId,
        isEmerald = false,
      )

      b.switchUpscale.isChecked = upscaleOn
      b.llUpscaleControls.visibility = if (upscaleOn) View.VISIBLE else View.GONE

      styleCard(b.cardTypeHumans, b.tvTypeHumansTitle, type == UpscaleType.HUMANS_CGI, isEmerald = true)
      styleCard(b.cardTypeAnimation, b.tvTypeAnimationTitle, type == UpscaleType.ANIMATION, isEmerald = true)
      val ctx = requireContext()
      val activeEmerald = ContextCompat.getColor(ctx, R.color.s2k_emerald)
      val inactiveText = ContextCompat.getColor(ctx, R.color.s2k_text_secondary)
      b.ivTypeHumans.imageTintList = ColorStateList.valueOf(
        if (type == UpscaleType.HUMANS_CGI) activeEmerald else inactiveText,
      )
      b.ivTypeAnimation.imageTintList = ColorStateList.valueOf(
        if (type == UpscaleType.ANIMATION) activeEmerald else inactiveText,
      )

      styleCard(b.cardPowerSmooth, b.tvPowerSmooth, power == UpscalePower.SMOOTH, isEmerald = true)
      styleCard(b.cardPowerFast, b.tvPowerFast, power == UpscalePower.FAST, isEmerald = true)
      styleCard(b.cardPowerStable, b.tvPowerStable, power == UpscalePower.STABLE, isEmerald = true)
      styleCard(b.cardPowerHigh, b.tvPowerHigh, power == UpscalePower.HIGH, isEmerald = true)
      styleCard(b.cardPowerExtreme, b.tvPowerExtreme, power == UpscalePower.EXTREME, isEmerald = true)
      styleCard(b.cardPowerUltraForce, b.tvPowerUltraForce, power == UpscalePower.ULTRAFORCE, isEmerald = true)

      b.switchSplitCompare.isChecked = engine.prefs.splitCompare && upscaleOn
      refreshDiagnostics(engine.diagnostics)
    } finally {
      isBindingUi = false
    }
  }

  private fun styleCard(card: MaterialCardView, title: TextView, selected: Boolean, isEmerald: Boolean) {
    val ctx = requireContext()
    val strokeColor = if (selected) {
      ContextCompat.getColor(ctx, if (isEmerald) R.color.s2k_emerald else R.color.s2k_primary)
    } else {
      ContextCompat.getColor(ctx, R.color.s2k_stroke)
    }
    val bgColor = if (selected) {
      ContextCompat.getColor(ctx, if (isEmerald) R.color.s2k_emerald_soft else R.color.s2k_primary_soft)
    } else {
      ContextCompat.getColor(ctx, R.color.s2k_surface_raised)
    }
    val textColor = if (selected) {
      ContextCompat.getColor(ctx, if (isEmerald) R.color.s2k_emerald else R.color.s2k_primary)
    } else {
      ContextCompat.getColor(ctx, R.color.s2k_text_primary)
    }
    card.strokeColor = strokeColor
    card.strokeWidth = (if (selected) 2 else 1) * resources.displayMetrics.density.toInt().coerceAtLeast(1)
    card.setCardBackgroundColor(bgColor)
    title.setTextColor(textColor)
  }

  private fun styleSegButtons(buttons: List<MaterialButton>, checkedId: Int, isEmerald: Boolean) {
    val ctx = requireContext()
    val activeAccent = ContextCompat.getColor(ctx, if (isEmerald) R.color.s2k_emerald else R.color.s2k_primary)
    val activeBg = ContextCompat.getColor(ctx, if (isEmerald) R.color.s2k_emerald_soft else R.color.s2k_primary_soft)
    val idleStroke = ContextCompat.getColor(ctx, R.color.s2k_stroke)
    val idleText = ContextCompat.getColor(ctx, R.color.s2k_text_secondary)
    val transparent = ContextCompat.getColor(ctx, android.R.color.transparent)
    for (btn in buttons) {
      val sel = btn.id == checkedId
      btn.backgroundTintList = ColorStateList.valueOf(if (sel) activeBg else transparent)
      btn.strokeColor = ColorStateList.valueOf(if (sel) activeAccent else idleStroke)
      btn.setTextColor(if (sel) activeAccent else idleText)
    }
  }

  override fun onDestroyView() {
    _binding = null
    super.onDestroyView()
  }
}
