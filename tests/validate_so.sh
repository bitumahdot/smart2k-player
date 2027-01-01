#!/usr/bin/env bash
set -euo pipefail

OUT_DIR="${1:-dist/arm64-v8a}"
READELF="${READELF:-readelf}"

LIBS=(
  "libsmart2k_core.so"
  "libffmpeg.so"
  "libsmart2k_render.so"
  "libsmart2k_upscale.so"
)

echo "=== Validating 4 independent Smart2K shared libraries in ${OUT_DIR} ==="

for lib in "${LIBS[@]}"; do
  path="${OUT_DIR}/${lib}"
  if [[ ! -s "${path}" ]]; then
    echo "ERROR: Missing or empty library: ${path}" >&2
    exit 1
  fi

  size_bytes=$(stat -c%s "${path}")
  if (( size_bytes < 4096 )); then
    echo "ERROR: Suspiciously tiny library (${size_bytes} bytes): ${path}" >&2
    exit 1
  fi

  hdr=$("${READELF}" -h "${path}")
  if ! grep -q "ELF64" <<< "${hdr}"; then
    echo "ERROR: ${lib} is not ELF64." >&2
    exit 1
  fi
  if ! grep -q "AArch64" <<< "${hdr}"; then
    echo "ERROR: ${lib} is not AArch64 (arm64-v8a)." >&2
    exit 1
  fi
  if ! grep -q "DYN (Shared object file)" <<< "${hdr}"; then
    echo "ERROR: ${lib} is not a shared object." >&2
    exit 1
  fi

  # Verify Android 15 16 KB page-size alignment on LOAD segments
  if ! "${READELF}" -lW "${path}" | awk '$1=="LOAD"{print $NF}' | grep -vqE '^0x(4000|8000|10000|20000|40000)$'; then
    echo "[PASS] ${lib}: ELF64 AArch64, ${size_bytes} bytes, 16KB-aligned"
  else
    echo "ERROR: ${lib} LOAD segment alignment is less than 16 KB!" >&2
    "${READELF}" -lW "${path}" | awk '$1=="LOAD"' >&2
    exit 1
  fi

  echo "  DT_NEEDED:"
  needed=$("${READELF}" -d "${path}" | grep NEEDED || true)
  printf '%s\n' "${needed}"

  # Ensure the four libraries stay independent (never merged or hard-coupled).
  for other in "${LIBS[@]}"; do
    if [[ "${other}" != "${lib}" ]]; then
      if grep -Fq "Shared library: [${other}]" <<< "${needed}"; then
        echo "ERROR: ${lib} must stay independent of ${other}!" >&2
        exit 1
      fi
    fi
  done
done

check_sym() {
  local lib="$1"
  local sym="$2"
  if ! "${READELF}" --dyn-syms -W "${OUT_DIR}/${lib}" | awk '{print $8}' | grep -Fx "${sym}" >/dev/null; then
    echo "ERROR: Missing required exported symbol '${sym}' in ${lib}" >&2
    exit 1
  fi
}

check_sym "libsmart2k_core.so" "smart2k_set_settings"
check_sym "libsmart2k_core.so" "smart2k_optimize"
check_sym "libsmart2k_core.so" "smart2k_optimize_ex"
check_sym "libsmart2k_core.so" "Java_com_smart2k_player_nativecore_Smart2KCoreBridge_setSettings"
check_sym "libsmart2k_core.so" "Java_com_smart2k_player_nativecore_Smart2KCoreBridge_optimize"

check_sym "libffmpeg.so" "avcodec_find_decoder_by_name"
check_sym "libffmpeg.so" "avformat_open_input"
check_sym "libffmpeg.so" "smart2k_ff_query_caps"
check_sym "libffmpeg.so" "smart2k_ff_open_video_decoder"
check_sym "libffmpeg.so" "smart2k_ff_verify_decoded_dims"

check_sym "libsmart2k_render.so" "smart2k_render_create"
check_sym "libsmart2k_render.so" "smart2k_render_init_gl"
check_sym "libsmart2k_render.so" "smart2k_render_process_frame"
check_sym "libsmart2k_render.so" "smart2k_render_present"

check_sym "libsmart2k_upscale.so" "smart2k_upscale_create"
check_sym "libsmart2k_upscale.so" "smart2k_upscale_configure"
check_sym "libsmart2k_upscale.so" "smart2k_upscale_process_gl"
check_sym "libsmart2k_upscale.so" "smart2k_upscale_process_ai_rgba"
check_sym "libsmart2k_upscale.so" "smart2k_upscale_anime4k_commit"

echo "=== ALL 4 SHARED LIBRARIES PASSED ELF, ALIGNMENT, INDEPENDENCE, AND SYMBOL CHECKS ==="
