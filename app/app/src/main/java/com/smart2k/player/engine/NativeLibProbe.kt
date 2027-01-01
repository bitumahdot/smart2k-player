package com.smart2k.player.engine

import android.content.Context
import com.smart2k.player.nativecore.Smart2KCoreBridge
import java.io.File

data class NativeLibStatus(
  val name: String,
  val present: Boolean,
  val sizeKb: Long,
  val detail: String,
)

object NativeLibProbe {
  fun inspectAll(context: Context): List<NativeLibStatus> {
    val nativeDir = File(context.applicationInfo.nativeLibraryDir)
    fun check(fileName: String, detail: String): NativeLibStatus {
      val f = File(nativeDir, fileName)
      val exists = f.exists() && f.length() > 0
      return NativeLibStatus(
        name = fileName,
        present = exists,
        sizeKb = if (exists) f.length() / 1024L else 0L,
        detail = detail,
      )
    }

    return listOf(
      check("libsmart2k_core.so", if (Smart2KCoreBridge.isLoaded) "Loaded (${Smart2KCoreBridge.safeVersion()})" else "Not loaded"),
      check("libffmpeg.so", "FFmpeg 9.1 + dav1d 1.6.0"),
      check("libsmart2k_render.so", "GLES3 2K + HDR10/HDR10+"),
      check("libsmart2k_upscale.so", "Anime4K + AMD CAS + LiteRT"),
      check("libmpv.so", "Playback & GLSL Hook Backend"),
    )
  }
}
