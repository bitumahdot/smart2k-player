package com.smart2k.player.ui

import android.content.Context
import android.util.AttributeSet
import com.smart2k.player.engine.Smart2KEngine
import `is`.xyz.mpv.BaseMPVView
import `is`.xyz.mpv.MPVLib

/**
 * Minimal pure-Kotlin wrapper around mpv-android's BaseMPVView.
 * Wires Smart2K pre-init options (gpu / opengl / rgba16f / shader cache) and property observers.
 */
class Smart2KMPVView(
  context: Context,
  attrs: AttributeSet?,
) : BaseMPVView(context, attrs) {

  lateinit var engine: Smart2KEngine

  override fun initOptions() {
    if (::engine.isInitialized) {
      engine.applyPreInitOptions()
    } else {
      MPVLib.setOptionString("vo", "gpu")
      MPVLib.setOptionString("gpu-api", "opengl")
      MPVLib.setOptionString("fbo-format", "rgba16f")
      MPVLib.setOptionString("hwdec", "mediacodec,mediacodec-copy,no")
    }
    // Keep subtitles crisp and clean over upscaled 2K output.
    MPVLib.setOptionString("sub-auto", "fuzzy")
    MPVLib.setOptionString("sub-font-size", "46")
    MPVLib.setOptionString("keep-open", "yes")
    MPVLib.setOptionString("save-position-on-quit", "no")
  }

  override fun observeProperties() {
    MPVLib.observeProperty("pause", MPVLib.MpvFormat.MPV_FORMAT_FLAG)
    MPVLib.observeProperty("eof-reached", MPVLib.MpvFormat.MPV_FORMAT_FLAG)
    MPVLib.observeProperty("time-pos", MPVLib.MpvFormat.MPV_FORMAT_DOUBLE)
    MPVLib.observeProperty("duration", MPVLib.MpvFormat.MPV_FORMAT_DOUBLE)
    MPVLib.observeProperty("video-params/w", MPVLib.MpvFormat.MPV_FORMAT_INT64)
    MPVLib.observeProperty("video-params/h", MPVLib.MpvFormat.MPV_FORMAT_INT64)
    MPVLib.observeProperty("video-codec", MPVLib.MpvFormat.MPV_FORMAT_STRING)
  }

  override fun postInitOptions() {
    // Shaders and surface supersampling are applied dynamically once video-params arrive.
  }
}
