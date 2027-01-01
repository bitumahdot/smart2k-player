package com.smart2k.player.ui

import android.content.res.ColorStateList
import android.graphics.Bitmap
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Size
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.core.content.ContextCompat
import androidx.recyclerview.widget.RecyclerView
import com.smart2k.player.R
import com.smart2k.player.databinding.ItemVideoBinding
import java.util.Locale
import java.util.concurrent.Executors

data class VideoEntry(
  val uri: Uri,
  val title: String,
  val meta: String,
  val durationMs: Long = 0L,
)

class VideoAdapter(
  private val onClick: (VideoEntry) -> Unit,
) : RecyclerView.Adapter<VideoAdapter.VH>() {

  private val items = mutableListOf<VideoEntry>()
  private val thumbCache = mutableMapOf<String, Bitmap>()
  private val executor = Executors.newFixedThreadPool(2)
  private val mainHandler = Handler(Looper.getMainLooper())

  fun submitList(newItems: List<VideoEntry>) {
    items.clear()
    items.addAll(newItems)
    notifyDataSetChanged()
  }

  fun shutdown() {
    executor.shutdownNow()
    thumbCache.clear()
  }

  override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): VH {
    val binding = ItemVideoBinding.inflate(LayoutInflater.from(parent.context), parent, false)
    return VH(binding)
  }

  override fun getItemCount(): Int = items.size

  override fun onBindViewHolder(holder: VH, position: Int) {
    val item = items[position]
    val b = holder.binding
    b.tvTitle.text = item.title
    b.tvMeta.text = item.meta
    if (item.durationMs > 0L) {
      b.tvDurationBadge.visibility = View.VISIBLE
      b.tvDurationBadge.text = formatDuration(item.durationMs / 1000L)
    } else {
      b.tvDurationBadge.visibility = View.GONE
    }

    val key = item.uri.toString()
    b.ivThumb.tag = key
    val cached = thumbCache[key]
    if (cached != null && !cached.isRecycled) {
      b.ivThumb.imageTintList = null
      b.ivThumb.setImageBitmap(cached)
    } else {
      b.ivThumb.setImageResource(R.drawable.ic_movie)
      b.ivThumb.imageTintList = ColorStateList.valueOf(
        ContextCompat.getColor(b.root.context, R.color.s2k_text_muted),
      )
      val appCtx = b.root.context.applicationContext
      executor.execute {
        val bmp = runCatching {
          if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            appCtx.contentResolver.loadThumbnail(item.uri, Size(240, 140), null)
          } else {
            val mmr = MediaMetadataRetriever()
            try {
              mmr.setDataSource(appCtx, item.uri)
              mmr.getFrameAtTime(1_000_000L, MediaMetadataRetriever.OPTION_CLOSEST_SYNC)
            } finally {
              mmr.release()
            }
          }
        }.getOrNull()

        if (bmp != null) {
          mainHandler.post {
            thumbCache[key] = bmp
            if (b.ivThumb.tag == key) {
              b.ivThumb.imageTintList = null
              b.ivThumb.setImageBitmap(bmp)
            }
          }
        }
      }
    }

    b.root.setOnClickListener { onClick(item) }
  }

  class VH(val binding: ItemVideoBinding) : RecyclerView.ViewHolder(binding.root)

  companion object {
    fun formatDuration(totalSec: Long): String {
      val s = totalSec.coerceAtLeast(0L)
      val hrs = s / 3600L
      val mins = (s % 3600L) / 60L
      val secs = s % 60L
      return if (hrs > 0) {
        String.format(Locale.US, "%d:%02d:%02d", hrs, mins, secs)
      } else {
        String.format(Locale.US, "%02d:%02d", mins, secs)
      }
    }
  }
}
