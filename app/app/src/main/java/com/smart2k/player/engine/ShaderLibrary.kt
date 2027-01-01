package com.smart2k.player.engine

import android.content.Context
import java.io.File
import java.io.FileOutputStream

/**
 * Extracts genuine upstream bloc97/Anime4K, AMD FidelityFX CAS, and SplitCompare
 * GLSL hook shaders from APK assets into filesDir/shaders/.
 */
class ShaderLibrary(private val context: Context) {
  private val shaderDir = File(context.filesDir, "shaders")

  @Volatile
  private var initialized = false

  fun initialize(): Boolean {
    if (initialized && shaderDir.exists()) return true
    return runCatching {
      if (!shaderDir.exists() && !shaderDir.mkdirs()) return false
      val files = context.assets.list("shaders") ?: return false
      for (name in files) {
        if (!name.endsWith(".glsl")) continue
        val dest = File(shaderDir, name)
        val bytes = context.assets.open("shaders/$name").use { it.readBytes() }
        if (!dest.exists() || dest.length() != bytes.size.toLong()) {
          FileOutputStream(dest).use { it.write(bytes) }
        }
      }
      initialized = true
      true
    }.getOrDefault(false)
  }

  fun pathOf(fileName: String): String? {
    if (!initialize()) return null
    val f = File(shaderDir, fileName)
    return if (f.exists() && f.length() > 0) f.absolutePath else null
  }
}
