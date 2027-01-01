package com.smart2k.player.engine

import android.content.Context
import android.content.SharedPreferences
import org.json.JSONArray
import org.json.JSONObject

data class RecentVideoItem(
  val uri: String,
  val title: String,
  val lastPlayedMs: Long,
)

class Smart2KPrefs(context: Context) {
  private val prefs: SharedPreferences =
    context.applicationContext.getSharedPreferences("smart2k_prefs", Context.MODE_PRIVATE)

  var renderMode: String
    get() = prefs.getString("render_mode", "QUALITY_2K") ?: "QUALITY_2K"
    set(value) = prefs.edit().putString("render_mode", value).apply()

  /** Surface supersampling: "NATIVE", "1.5K", or "2K" (forces true 2560x1440 EGL surface). */
  var surfaceScale: String
    get() = prefs.getString("surface_scale", "2K") ?: "2K"
    set(value) = prefs.edit().putString("surface_scale", value).apply()

  /** HDR tone-mapping curve: "bt.2390", "hable", "mobius", "clip". */
  var toneMapping: String
    get() = prefs.getString("tone_mapping", "bt.2390") ?: "bt.2390"
    set(value) = prefs.edit().putString("tone_mapping", value).apply()

  var upscaleOn: Boolean
    get() = prefs.getBoolean("upscale_on", true)
    set(value) = prefs.edit().putBoolean("upscale_on", value).apply()

  var upscaleType: String
    get() = prefs.getString("upscale_type", "ANIMATION") ?: "ANIMATION"
    set(value) = prefs.edit().putString("upscale_type", value).apply()

  var upscalePower: String
    get() = prefs.getString("upscale_power", "STABLE") ?: "STABLE"
    set(value) = prefs.edit().putString("upscale_power", value).apply()

  var splitCompare: Boolean
    get() = prefs.getBoolean("split_compare", false)
    set(value) = prefs.edit().putBoolean("split_compare", value).apply()

  fun addRecent(uri: String, title: String) {
    val list = getRecents().filterNot { it.uri == uri }.toMutableList()
    list.add(0, RecentVideoItem(uri, title, System.currentTimeMillis()))
    val arr = JSONArray()
    list.take(10).forEach { item ->
      arr.put(
        JSONObject()
          .put("uri", item.uri)
          .put("title", item.title)
          .put("ts", item.lastPlayedMs),
      )
    }
    prefs.edit().putString("recents_json", arr.toString()).apply()
  }

  fun getRecents(): List<RecentVideoItem> {
    val raw = prefs.getString("recents_json", null) ?: return emptyList()
    return runCatching {
      val arr = JSONArray(raw)
      buildList {
        for (i in 0 until arr.length()) {
          val obj = arr.getJSONObject(i)
          add(
            RecentVideoItem(
              uri = obj.getString("uri"),
              title = obj.optString("title", "Video"),
              lastPlayedMs = obj.optLong("ts", 0L),
            ),
          )
        }
      }
    }.getOrDefault(emptyList())
  }
}
