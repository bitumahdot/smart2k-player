package com.smart2k.player.ui

import android.annotation.SuppressLint
import android.content.Intent
import android.content.res.ColorStateList
import android.media.AudioManager
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.View
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.google.android.material.slider.Slider
import com.smart2k.player.R
import com.smart2k.player.databinding.ActivityPlayerBinding
import com.smart2k.player.engine.ShaderLibrary
import com.smart2k.player.engine.Smart2KEngine
import com.smart2k.player.engine.Smart2KPrefs
import `is`.xyz.mpv.MPVLib
import `is`.xyz.mpv.MPVNode
import java.util.Locale
import kotlin.math.abs

class PlayerActivity :
  AppCompatActivity(),
  MPVLib.EventObserver,
  Smart2KBottomSheet.Host,
  TracksBottomSheet.Host {

  companion object {
    const val EXTRA_TITLE = "extra_title"
    private const val TAG = "PlayerActivity"
    private const val TAG_SMART2K_SHEET = "smart2k_sheet"
    private const val TAG_TRACKS_SHEET = "tracks_sheet"
    private const val TELEMETRY_INTERVAL_MS = 2000L
    private const val AUTO_HIDE_MS = 4000L
  }

  private enum class AspectPreset(val label: String, val aspectOverride: String, val panscan: Double) {
    FIT("Fit", "-1", 0.0),
    FILL("Fill", "-1", 1.0),
    RATIO_16_9("16:9", "16:9", 0.0),
    ZOOM("Zoom", "-1", 0.5),
  }

  private lateinit var binding: ActivityPlayerBinding
  private lateinit var prefs: Smart2KPrefs
  private lateinit var engine: Smart2KEngine
  private lateinit var audioManager: AudioManager

  private val handler = Handler(Looper.getMainLooper())
  private var mpvInitialized = false
  private var controlsVisible = true
  private var isPaused = false
  private var isUserSeeking = false
  private var durationSec = 0.0
  private var currentPosSec = 0.0
  private var aspectIndex = 0

  private val hideControlsRunnable = Runnable { setControlsVisible(false) }
  private val hideGestureBadgeRunnable = Runnable { binding.tvGestureBadge.visibility = View.GONE }
  private val telemetryRunnable = object : Runnable {
    override fun run() {
      if (mpvInitialized && !isFinishing && !isDestroyed) {
        val diag = engine.apply(binding.mpvView.holder, showOsd = false, telemetryOnly = true)
        updateHud(diag)
        (supportFragmentManager.findFragmentByTag(TAG_SMART2K_SHEET) as? Smart2KBottomSheet)
          ?.refreshDiagnostics(diag)
      }
      handler.postDelayed(this, TELEMETRY_INTERVAL_MS)
    }
  }

  private val externalSubLauncher = registerForActivityResult(
    ActivityResultContracts.OpenDocument(),
  ) { uri: Uri? ->
    if (uri != null && mpvInitialized) {
      runCatching {
        contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
      }
      val resolved = resolvePlayableUri(uri)
      if (resolved != null) {
        runCatching { MPVLib.command("sub-add", resolved) }
        showGestureBadge("External subtitle added")
      }
    }
  }

  override fun smart2KEngine(): Smart2KEngine = engine

  override fun applySmart2KNow(showOsd: Boolean) {
    if (!mpvInitialized) return
    val diag = engine.apply(binding.mpvView.holder, showOsd = showOsd, telemetryOnly = false)
    updateHud(diag)
    updateSplitButtonUi()
  }

  override fun onPickExternalSubtitle() {
    externalSubLauncher.launch(arrayOf("*/*"))
  }

  override fun onCreate(savedInstanceState: Bundle?) {
    super.onCreate(savedInstanceState)
    binding = ActivityPlayerBinding.inflate(layoutInflater)
    setContentView(binding.root)
    enterImmersiveMode()

    audioManager = getSystemService(AUDIO_SERVICE) as AudioManager
    prefs = Smart2KPrefs(this)
    engine = Smart2KEngine(this, prefs, ShaderLibrary(this))

    binding.mpvView.engine = engine
    binding.mpvView.initialize(filesDir.path, cacheDir.path)
    mpvInitialized = true
    MPVLib.addObserver(this)

    wireControls()
    setupGestures()
    updateSplitButtonUi()

    val title = intent.getStringExtra(EXTRA_TITLE) ?: intent.data?.lastPathSegment ?: "Video"
    binding.tvVideoTitle.text = title
    openIntentUri(intent)

    scheduleAutoHide()
    handler.postDelayed(telemetryRunnable, TELEMETRY_INTERVAL_MS)
  }

  override fun onNewIntent(intent: Intent) {
    super.onNewIntent(intent)
    setIntent(intent)
    val title = intent.getStringExtra(EXTRA_TITLE) ?: intent.data?.lastPathSegment ?: "Video"
    binding.tvVideoTitle.text = title
    openIntentUri(intent)
  }

  private fun openIntentUri(intent: Intent?) {
    val uri = intent?.data ?: return
    val playable = resolvePlayableUri(uri) ?: run {
      Log.e(TAG, "Unable to resolve URI: $uri")
      showGestureBadge("Cannot open video")
      return
    }
    Log.d(TAG, "Loading video URI (scheme=${uri.scheme})")
    runCatching { binding.mpvView.playFile(playable) }
      .onFailure { Log.e(TAG, "playFile failed", it) }
  }

  @SuppressLint("Recycle")
  private fun resolvePlayableUri(uri: Uri): String? = when (uri.scheme?.lowercase(Locale.US)) {
    "content" -> runCatching {
      contentResolver.openFileDescriptor(uri, "r")?.detachFd()?.let { fd -> "fd://$fd" }
    }.getOrNull()
    "file" -> uri.path ?: uri.toString()
    "http", "https", "rtsp", "rtmp" -> uri.toString()
    null -> uri.path ?: uri.toString()
    else -> uri.toString()
  }

  private fun wireControls() {
    binding.btnBack.setOnClickListener { finish() }

    binding.btnPlayPause.setOnClickListener {
      if (!mpvInitialized) return@setOnClickListener
      runCatching { MPVLib.setPropertyBoolean("pause", !isPaused) }
      scheduleAutoHide()
    }

    binding.btnBack10.setOnClickListener {
      seekRelative(-10)
      scheduleAutoHide()
    }

    binding.btnFwd10.setOnClickListener {
      seekRelative(10)
      scheduleAutoHide()
    }

    binding.btnAspect.setOnClickListener {
      aspectIndex = (aspectIndex + 1) % AspectPreset.entries.size
      val preset = AspectPreset.entries[aspectIndex]
      binding.btnAspect.text = preset.label
      runCatching {
        MPVLib.setPropertyString("video-aspect-override", preset.aspectOverride)
        MPVLib.setPropertyDouble("panscan", preset.panscan)
      }
      showGestureBadge("Aspect: ${preset.label}")
      scheduleAutoHide()
    }

    binding.btnTracks.setOnClickListener {
      handler.removeCallbacks(hideControlsRunnable)
      if (supportFragmentManager.findFragmentByTag(TAG_TRACKS_SHEET) == null) {
        TracksBottomSheet().show(supportFragmentManager, TAG_TRACKS_SHEET)
      }
    }

    binding.btnSmart2K.setOnClickListener {
      handler.removeCallbacks(hideControlsRunnable)
      if (supportFragmentManager.findFragmentByTag(TAG_SMART2K_SHEET) == null) {
        Smart2KBottomSheet().show(supportFragmentManager, TAG_SMART2K_SHEET)
      }
    }

    binding.btnSplitCompare.setOnClickListener {
      val next = !(prefs.splitCompare && prefs.upscaleOn)
      if (next && !prefs.upscaleOn) {
        prefs.upscaleOn = true
      }
      prefs.splitCompare = next
      applySmart2KNow(showOsd = true)
      showGestureBadge(if (next) "Split: LEFT Enhanced | RIGHT Original" else "Split Compare Off")
      scheduleAutoHide()
    }

    binding.sliderSeek.addOnSliderTouchListener(object : Slider.OnSliderTouchListener {
      override fun onStartTrackingTouch(slider: Slider) {
        isUserSeeking = true
        handler.removeCallbacks(hideControlsRunnable)
      }

      override fun onStopTrackingTouch(slider: Slider) {
        isUserSeeking = false
        val target = slider.value.toDouble()
        runCatching { MPVLib.command("seek", target.toString(), "absolute") }
        scheduleAutoHide()
      }
    })
    binding.sliderSeek.addOnChangeListener { _, value, fromUser ->
      if (fromUser) {
        binding.tvTimePos.text = VideoAdapter.formatDuration(value.toLong())
      }
    }
  }

  @SuppressLint("ClickableViewAccessibility")
  private fun setupGestures() {
    var gestureMode = 0 // 0=none, 1=brightness, 2=volume
    var startBrightness = 0.5f
    var startVolume = 0
    val maxVolume = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC).coerceAtLeast(1)

    val detector = GestureDetector(
      this,
      object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(e: MotionEvent): Boolean {
          gestureMode = 0
          return true
        }

        override fun onSingleTapConfirmed(e: MotionEvent): Boolean {
          setControlsVisible(!controlsVisible)
          return true
        }

        override fun onDoubleTap(e: MotionEvent): Boolean {
          val isLeft = e.x < binding.touchLayer.width / 2f
          seekRelative(if (isLeft) -10 else 10)
          return true
        }

        override fun onScroll(
          e1: MotionEvent?,
          e2: MotionEvent,
          distanceX: Float,
          distanceY: Float,
        ): Boolean {
          val start = e1 ?: return false
          val dy = start.y - e2.y
          val dx = abs(start.x - e2.x)
          if (gestureMode == 0) {
            if (abs(dy) < 24f || dx > abs(dy)) return false
            if (start.x < binding.touchLayer.width / 2f) {
              gestureMode = 1
              val cur = window.attributes.screenBrightness
              startBrightness = if (cur in 0.01f..1f) cur else 0.5f
            } else {
              gestureMode = 2
              startVolume = audioManager.getStreamVolume(AudioManager.STREAM_MUSIC)
            }
          }

          val h = binding.touchLayer.height.coerceAtLeast(1).toFloat()
          val delta = (dy / h) * 1.4f
          if (gestureMode == 1) {
            val next = (startBrightness + delta).coerceIn(0.02f, 1.0f)
            val lp = window.attributes
            lp.screenBrightness = next
            window.attributes = lp
            showGestureBadge("Brightness ${(next * 100).toInt()}%")
          } else if (gestureMode == 2) {
            val nextVol = (startVolume + delta * maxVolume).toInt().coerceIn(0, maxVolume)
            audioManager.setStreamVolume(AudioManager.STREAM_MUSIC, nextVol, 0)
            showGestureBadge("Volume ${(nextVol * 100) / maxVolume}%")
          }
          return true
        }
      },
    )

    binding.touchLayer.setOnTouchListener { _, event ->
      detector.onTouchEvent(event)
      true
    }
  }

  private fun seekRelative(seconds: Int) {
    if (!mpvInitialized) return
    runCatching { MPVLib.command("seek", seconds.toString(), "relative") }
    showGestureBadge(if (seconds > 0) "+${seconds}s" else "${seconds}s")
  }

  private fun setControlsVisible(visible: Boolean) {
    controlsVisible = visible
    binding.controlsOverlay.animate()
      .alpha(if (visible) 1f else 0f)
      .setDuration(180L)
      .withStartAction { if (visible) binding.controlsOverlay.visibility = View.VISIBLE }
      .withEndAction { if (!visible) binding.controlsOverlay.visibility = View.GONE }
      .start()
    if (visible) scheduleAutoHide() else handler.removeCallbacks(hideControlsRunnable)
  }

  private fun scheduleAutoHide() {
    handler.removeCallbacks(hideControlsRunnable)
    if (!isPaused) {
      handler.postDelayed(hideControlsRunnable, AUTO_HIDE_MS)
    }
  }

  private fun showGestureBadge(text: String) {
    binding.tvGestureBadge.text = text
    binding.tvGestureBadge.visibility = View.VISIBLE
    handler.removeCallbacks(hideGestureBadgeRunnable)
    handler.postDelayed(hideGestureBadgeRunnable, 950L)
  }

  private fun updateHud(d: Smart2KEngine.Diagnostics) {
    val label = buildString {
      append(d.effectiveRender.label)
      append(" • ")
      append(d.surfaceRes)
      if (d.fps > 0f) {
        append(String.format(Locale.US, " • %.1f fps", d.fps))
      }
      append(" • T${d.thermal}")
    }
    binding.tvHudPill.text = label
    val colorRes = when {
      d.thermal >= 3 -> R.color.s2k_error
      d.thermal >= 2 -> R.color.s2k_amber
      else -> R.color.s2k_emerald
    }
    binding.tvHudPill.setTextColor(ContextCompat.getColor(this, colorRes))
    binding.llSplitLabels.visibility = if (d.splitCompare) View.VISIBLE else View.GONE
  }

  private fun updateSplitButtonUi() {
    val active = prefs.splitCompare && prefs.upscaleOn
    val accent = ContextCompat.getColor(this, if (active) R.color.s2k_primary else R.color.s2k_text_primary)
    val bg = ContextCompat.getColor(this, if (active) R.color.s2k_primary_soft else R.color.s2k_surface_overlay)
    val stroke = ContextCompat.getColor(this, if (active) R.color.s2k_primary else R.color.s2k_stroke)
    binding.btnSplitCompare.setTextColor(accent)
    binding.btnSplitCompare.iconTint = ColorStateList.valueOf(accent)
    binding.btnSplitCompare.backgroundTintList = ColorStateList.valueOf(bg)
    binding.btnSplitCompare.strokeColor = ColorStateList.valueOf(stroke)
    binding.llSplitLabels.visibility = if (active) View.VISIBLE else View.GONE
  }

  private fun enterImmersiveMode() {
    WindowCompat.setDecorFitsSystemWindows(window, false)
    val controller = WindowInsetsControllerCompat(window, binding.root)
    controller.hide(WindowInsetsCompat.Type.systemBars())
    controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
  }

  // ==================== MPVLib.EventObserver ====================

  override fun eventProperty(property: String) {}

  override fun eventProperty(property: String, value: Long) {
    // Video dimension changes emit MPV_EVENT_VIDEO_RECONFIG once both w and h are ready.
  }

  override fun eventProperty(property: String, value: Boolean) {
    runOnUiThread {
      if (property == "pause") {
        isPaused = value
        binding.btnPlayPause.setImageResource(if (value) R.drawable.ic_play else R.drawable.ic_pause)
        if (value) handler.removeCallbacks(hideControlsRunnable) else scheduleAutoHide()
      }
    }
  }

  override fun eventProperty(property: String, value: String) {
    if (property == "video-codec" && value.isNotBlank()) {
      runOnUiThread { applySmart2KNow(showOsd = false) }
    }
  }

  override fun eventProperty(property: String, value: Double) {
    runOnUiThread {
      if (property == "duration" && value > 0.0) {
        durationSec = value
        val nextTo = value.toFloat().coerceAtLeast(1f)
        if (binding.sliderSeek.value > nextTo) {
          binding.sliderSeek.value = nextTo
        }
        binding.sliderSeek.valueTo = nextTo
        binding.tvDuration.text = VideoAdapter.formatDuration(value.toLong())
      } else if (property == "time-pos" && !isUserSeeking && value >= 0.0) {
        currentPosSec = value
        val clamped = value.toFloat().coerceIn(binding.sliderSeek.valueFrom, binding.sliderSeek.valueTo)
        binding.sliderSeek.value = clamped
        binding.tvTimePos.text = VideoAdapter.formatDuration(value.toLong())
      }
    }
  }

  override fun eventProperty(property: String, value: MPVNode) {}

  override fun event(eventId: Int, data: MPVNode) {
    if (eventId == MPVLib.MpvEvent.MPV_EVENT_FILE_LOADED ||
      eventId == MPVLib.MpvEvent.MPV_EVENT_VIDEO_RECONFIG
    ) {
      runOnUiThread { applySmart2KNow(showOsd = eventId == MPVLib.MpvEvent.MPV_EVENT_FILE_LOADED) }
    }
  }

  // ==================== Lifecycle ====================

  override fun onPause() {
    if (mpvInitialized && !isInPictureInPictureMode) {
      runCatching { MPVLib.setPropertyBoolean("pause", true) }
    }
    super.onPause()
  }

  override fun onDestroy() {
    handler.removeCallbacksAndMessages(null)
    if (mpvInitialized) {
      mpvInitialized = false
      runCatching { MPVLib.removeObserver(this) }
      runCatching { binding.mpvView.destroy() }
    }
    super.onDestroy()
  }
}
