package com.smart2k.player.ui

import android.Manifest
import android.content.ContentUris
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.MediaStore
import android.provider.OpenableColumns
import android.view.LayoutInflater
import android.view.View
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.recyclerview.widget.LinearLayoutManager
import com.smart2k.player.R
import com.smart2k.player.databinding.ActivityMainBinding
import com.smart2k.player.databinding.ItemNativeLibBinding
import com.smart2k.player.engine.NativeLibProbe
import com.smart2k.player.engine.Smart2KPrefs

class MainActivity : AppCompatActivity() {

  private lateinit var binding: ActivityMainBinding
  private lateinit var prefs: Smart2KPrefs
  private lateinit var adapter: VideoAdapter

  private val openDocLauncher = registerForActivityResult(
    ActivityResultContracts.OpenDocument(),
  ) { uri: Uri? ->
    if (uri != null) {
      runCatching {
        contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
      }
      val title = queryDisplayName(uri) ?: uri.lastPathSegment ?: "Video"
      launchPlayer(uri, title)
    }
  }

  private val permissionLauncher = registerForActivityResult(
    ActivityResultContracts.RequestPermission(),
  ) { granted ->
    if (granted) {
      binding.btnGrantPermission.visibility = View.GONE
    }
    refreshVideoList()
  }

  override fun onCreate(savedInstanceState: Bundle?) {
    super.onCreate(savedInstanceState)
    binding = ActivityMainBinding.inflate(layoutInflater)
    setContentView(binding.root)

    prefs = Smart2KPrefs(this)
    adapter = VideoAdapter { entry -> launchPlayer(entry.uri, entry.title) }
    binding.rvVideos.layoutManager = LinearLayoutManager(this)
    binding.rvVideos.adapter = adapter

    binding.btnOpenVideo.setOnClickListener {
      openDocLauncher.launch(arrayOf("video/*"))
    }
    binding.btnGrantPermission.setOnClickListener {
      permissionLauncher.launch(requiredMediaPermission())
    }

    renderNativeLibStatus()
    ensurePermissionAndLoad()
  }

  override fun onResume() {
    super.onResume()
    refreshVideoList()
  }

  override fun onDestroy() {
    adapter.shutdown()
    super.onDestroy()
  }

  private fun requiredMediaPermission(): String =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      Manifest.permission.READ_MEDIA_VIDEO
    } else {
      Manifest.permission.READ_EXTERNAL_STORAGE
    }

  private fun hasMediaPermission(): Boolean =
    ContextCompat.checkSelfPermission(this, requiredMediaPermission()) == PackageManager.PERMISSION_GRANTED

  private fun ensurePermissionAndLoad() {
    if (hasMediaPermission()) {
      binding.btnGrantPermission.visibility = View.GONE
      refreshVideoList()
    } else {
      binding.btnGrantPermission.visibility = View.VISIBLE
      refreshVideoList()
    }
  }

  private fun renderNativeLibStatus() {
    val statuses = NativeLibProbe.inspectAll(this)
    val okCount = statuses.count { it.present }
    binding.tvLibsSummary.text = "$okCount / ${statuses.size} OK"
    binding.tvLibsSummary.setTextColor(
      ContextCompat.getColor(
        this,
        if (okCount == statuses.size) R.color.s2k_emerald else R.color.s2k_amber,
      ),
    )

    binding.llNativeLibs.removeAllViews()
    val inflater = LayoutInflater.from(this)
    for (st in statuses) {
      val row = ItemNativeLibBinding.inflate(inflater, binding.llNativeLibs, false)
      row.tvLibName.text = st.name
      row.tvLibDetail.text = st.detail
      row.tvLibSize.text = if (st.present) "${st.sizeKb} KB" else "MISSING"
      val dotColor = ContextCompat.getColor(this, if (st.present) R.color.s2k_emerald else R.color.s2k_error)
      row.viewDot.backgroundTintList = ColorStateList.valueOf(dotColor)
      binding.llNativeLibs.addView(row.root)
    }
  }

  private fun refreshVideoList() {
    val list = mutableListOf<VideoEntry>()
    val seen = mutableSetOf<String>()

    // Always include recently opened files first (works even without broad storage permission).
    for (rec in prefs.getRecents()) {
      val uri = Uri.parse(rec.uri)
      if (seen.add(rec.uri)) {
        list.add(VideoEntry(uri = uri, title = rec.title, meta = "Recent"))
      }
    }

    if (hasMediaPermission()) {
      binding.btnGrantPermission.visibility = View.GONE
      val projection = arrayOf(
        MediaStore.Video.Media._ID,
        MediaStore.Video.Media.DISPLAY_NAME,
        MediaStore.Video.Media.DURATION,
        MediaStore.Video.Media.WIDTH,
        MediaStore.Video.Media.HEIGHT,
      )
      runCatching {
        contentResolver.query(
          MediaStore.Video.Media.EXTERNAL_CONTENT_URI,
          projection,
          null,
          null,
          "${MediaStore.Video.Media.DATE_MODIFIED} DESC",
        )?.use { cursor ->
          val idCol = cursor.getColumnIndexOrThrow(MediaStore.Video.Media._ID)
          val nameCol = cursor.getColumnIndexOrThrow(MediaStore.Video.Media.DISPLAY_NAME)
          val durCol = cursor.getColumnIndexOrThrow(MediaStore.Video.Media.DURATION)
          val wCol = cursor.getColumnIndexOrThrow(MediaStore.Video.Media.WIDTH)
          val hCol = cursor.getColumnIndexOrThrow(MediaStore.Video.Media.HEIGHT)
          var added = 0
          while (cursor.moveToNext() && added < 40) {
            val id = cursor.getLong(idCol)
            val contentUri = ContentUris.withAppendedId(MediaStore.Video.Media.EXTERNAL_CONTENT_URI, id)
            val key = contentUri.toString()
            if (!seen.add(key)) continue
            val name = cursor.getString(nameCol) ?: "Video"
            val dur = cursor.getLong(durCol)
            val w = cursor.getInt(wCol)
            val h = cursor.getInt(hCol)
            val meta = if (w > 0 && h > 0) "${w}x$h" else "Device video"
            list.add(VideoEntry(uri = contentUri, title = name, meta = meta, durationMs = dur))
            added++
          }
        }
      }
    } else {
      binding.btnGrantPermission.visibility = View.VISIBLE
    }

    adapter.submitList(list)
    binding.tvEmptyVideos.visibility = if (list.isEmpty()) View.VISIBLE else View.GONE
    binding.rvVideos.visibility = if (list.isEmpty()) View.GONE else View.VISIBLE
  }

  private fun queryDisplayName(uri: Uri): String? = runCatching {
    contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
      if (c.moveToFirst()) c.getString(0) else null
    }
  }.getOrNull()

  private fun launchPlayer(uri: Uri, title: String) {
    prefs.addRecent(uri.toString(), title)
    val intent = Intent(this, PlayerActivity::class.java).apply {
      data = uri
      putExtra(PlayerActivity.EXTRA_TITLE, title)
      addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    startActivity(intent)
  }
}
