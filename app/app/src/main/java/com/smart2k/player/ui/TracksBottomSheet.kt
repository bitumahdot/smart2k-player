package com.smart2k.player.ui

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.core.content.ContextCompat
import com.google.android.material.bottomsheet.BottomSheetDialogFragment
import com.smart2k.player.R
import com.smart2k.player.databinding.ItemTrackBinding
import com.smart2k.player.databinding.SheetTracksBinding
import `is`.xyz.mpv.MPVLib

class TracksBottomSheet : BottomSheetDialogFragment() {

  interface Host {
    fun onPickExternalSubtitle()
  }

  private data class TrackInfo(
    val id: Int,
    val type: String,
    val label: String,
    val selected: Boolean,
  )

  private var _binding: SheetTracksBinding? = null
  private val binding get() = _binding!!

  override fun onCreateView(
    inflater: LayoutInflater,
    container: ViewGroup?,
    savedInstanceState: Bundle?,
  ): View {
    _binding = SheetTracksBinding.inflate(inflater, container, false)
    return binding.root
  }

  override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
    super.onViewCreated(view, savedInstanceState)
    binding.btnAddExternalSub.setOnClickListener {
      dismiss()
      (activity as? Host)?.onPickExternalSubtitle()
    }
    populateTracks()
  }

  private fun populateTracks() {
    val count = runCatching { MPVLib.getPropertyInt("track-list/count") ?: 0 }.getOrDefault(0)
    val audioTracks = mutableListOf<TrackInfo>()
    val subTracks = mutableListOf<TrackInfo>()

    for (i in 0 until count) {
      val type = runCatching { MPVLib.getPropertyString("track-list/$i/type") ?: "" }.getOrDefault("")
      val id = runCatching { MPVLib.getPropertyInt("track-list/$i/id") ?: -1 }.getOrDefault(-1)
      if (id < 0 || (type != "audio" && type != "sub")) continue
      val title = runCatching { MPVLib.getPropertyString("track-list/$i/title") ?: "" }.getOrDefault("")
      val lang = runCatching { MPVLib.getPropertyString("track-list/$i/lang") ?: "" }.getOrDefault("")
      val codec = runCatching { MPVLib.getPropertyString("track-list/$i/codec") ?: "" }.getOrDefault("")
      val selected = runCatching { MPVLib.getPropertyBoolean("track-list/$i/selected") == true }.getOrDefault(false)

      val label = buildString {
        append("#$id ")
        if (title.isNotBlank()) append(title)
        else if (lang.isNotBlank()) append(lang.uppercase())
        else append(if (type == "audio") "Audio" else "Subtitle")
        if (lang.isNotBlank() && title.isNotBlank()) append(" [$lang]")
        if (codec.isNotBlank()) append(" • $codec")
      }
      val info = TrackInfo(id, type, label, selected)
      if (type == "audio") audioTracks.add(info) else subTracks.add(info)
    }

    val inflater = LayoutInflater.from(requireContext())
    binding.llAudioTracks.removeAllViews()
    for (t in audioTracks) {
      val item = ItemTrackBinding.inflate(inflater, binding.llAudioTracks, false)
      bindTrackRow(item, t.label, t.selected) {
        runCatching { MPVLib.setPropertyInt("aid", t.id) }
        dismiss()
      }
      binding.llAudioTracks.addView(item.root)
    }
    if (audioTracks.isEmpty()) {
      val item = ItemTrackBinding.inflate(inflater, binding.llAudioTracks, false)
      bindTrackRow(item, "No audio tracks", false) {}
      binding.llAudioTracks.addView(item.root)
    }

    binding.llSubTracks.removeAllViews()
    val noSubSelected = subTracks.none { it.selected }
    val offItem = ItemTrackBinding.inflate(inflater, binding.llSubTracks, false)
    bindTrackRow(offItem, getString(R.string.sub_off), noSubSelected) {
      runCatching { MPVLib.setPropertyString("sid", "no") }
      dismiss()
    }
    binding.llSubTracks.addView(offItem.root)

    for (t in subTracks) {
      val item = ItemTrackBinding.inflate(inflater, binding.llSubTracks, false)
      bindTrackRow(item, t.label, t.selected) {
        runCatching { MPVLib.setPropertyInt("sid", t.id) }
        dismiss()
      }
      binding.llSubTracks.addView(item.root)
    }
  }

  private fun bindTrackRow(item: ItemTrackBinding, label: String, selected: Boolean, onClick: () -> Unit) {
    val ctx = requireContext()
    item.tvTrackLabel.text = label
    item.ivTrackCheck.visibility = if (selected) View.VISIBLE else View.GONE
    item.root.strokeColor = ContextCompat.getColor(ctx, if (selected) R.color.s2k_emerald else R.color.s2k_stroke)
    item.root.setCardBackgroundColor(
      ContextCompat.getColor(ctx, if (selected) R.color.s2k_emerald_soft else R.color.s2k_surface),
    )
    item.root.setOnClickListener { onClick() }
  }

  override fun onDestroyView() {
    _binding = null
    super.onDestroyView()
  }
}
