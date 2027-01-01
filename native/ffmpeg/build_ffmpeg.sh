#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/ffmpeg.version"

ANDROID_NDK_HOME="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}"
if [[ -z "${ANDROID_NDK_HOME}" || ! -d "${ANDROID_NDK_HOME}" ]]; then
  echo "ERROR: ANDROID_NDK_HOME is not set or does not exist." >&2
  exit 1
fi

WORK_DIR="${1:-${SCRIPT_DIR}/build}"
OUT_DIR="${2:-${WORK_DIR}/out-arm64-v8a}"
PREFIX="${WORK_DIR}/prefix-arm64-v8a"
SRC_DIR="${WORK_DIR}/ffmpeg-${FFMPEG_VERSION}"
ARCHIVE="${WORK_DIR}/ffmpeg-${FFMPEG_VERSION}.tar.xz"
TOOLCHAIN="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64"
CC="${TOOLCHAIN}/bin/aarch64-linux-android${ANDROID_API}-clang"
CXX="${TOOLCHAIN}/bin/aarch64-linux-android${ANDROID_API}-clang++"
AR="${TOOLCHAIN}/bin/llvm-ar"
NM="${TOOLCHAIN}/bin/llvm-nm"
RANLIB="${TOOLCHAIN}/bin/llvm-ranlib"
STRIP="${TOOLCHAIN}/bin/llvm-strip"

mkdir -p "${WORK_DIR}" "${PREFIX}" "${OUT_DIR}"

if [[ ! -f "${PREFIX}/lib/libdav1d.a" ]]; then
  echo "ERROR: libdav1d.a not found at ${PREFIX}/lib/libdav1d.a. Run build_dav1d.sh first." >&2
  exit 1
fi

if [[ ! -f "${ARCHIVE}" ]]; then
  echo "Downloading FFmpeg ${FFMPEG_VERSION}..."
  curl -fsSL --retry 3 "${FFMPEG_URL}" -o "${ARCHIVE}"
fi

echo "${FFMPEG_SHA256}  ${ARCHIVE}" | sha256sum -c -

if [[ ! -d "${SRC_DIR}" ]]; then
  echo "Extracting FFmpeg ${FFMPEG_VERSION}..."
  tar -xJf "${ARCHIVE}" -C "${WORK_DIR}"
fi

export PKG_CONFIG_LIBDIR="${PREFIX}/lib/pkgconfig"
export PKG_CONFIG_PATH="${PREFIX}/lib/pkgconfig"

pushd "${SRC_DIR}" >/dev/null

# Verify build cleanliness between cached runs
if [[ -f config.mak ]]; then
  make distclean || true
fi

# Strictly disable everything and enable ONLY required decoders, demuxers, parsers, bsfs, and protocols.
# Note:
# - matroska demuxer covers both MKV and WebM.
# - mov demuxer covers both MOV and MP4.
# - AV1 uses libdav1d software decoding (up to 8 threads). Do NOT enable av1_mediacodec
#   because Snapdragon 695 has no hardware AV1 decoder.
# - hevc decoder supports HEVC 10-bit (YUV420P10LE).
# - MediaCodec HW decoders are enabled for HEVC, H.264, VP9, and VP8.
./configure \
  --prefix="${PREFIX}" \
  --target-os=android \
  --arch=aarch64 \
  --cpu=armv8-a \
  --enable-cross-compile \
  --cc="${CC}" \
  --cxx="${CXX}" \
  --ar="${AR}" \
  --nm="${NM}" \
  --ranlib="${RANLIB}" \
  --strip="${STRIP}" \
  --sysroot="${TOOLCHAIN}/sysroot" \
  --extra-cflags="-O3 -fPIC -I${PREFIX}/include -DANDROID -DNDEBUG" \
  --extra-ldflags="-L${PREFIX}/lib -Wl,-z,max-page-size=16384" \
  --extra-libs="-lm -lz -llog -landroid -lmediandk" \
  --pkg-config=pkg-config \
  --pkg-config-flags="--static" \
  --enable-static \
  --disable-shared \
  --enable-pic \
  --enable-pthreads \
  --enable-jni \
  --enable-mediacodec \
  --enable-libdav1d \
  --enable-avcodec \
  --enable-avformat \
  --enable-avutil \
  --enable-swresample \
  --enable-swscale \
  --disable-avdevice \
  --disable-avfilter \
  --disable-programs \
  --disable-doc \
  --disable-debug \
  --disable-symver \
  --disable-everything \
  --enable-decoder=hevc \
  --enable-decoder=h264 \
  --enable-decoder=libdav1d \
  --enable-decoder=vp9 \
  --enable-decoder=vp8 \
  --enable-decoder=eac3 \
  --enable-decoder=truehd \
  --enable-decoder=hevc_mediacodec \
  --enable-decoder=h264_mediacodec \
  --enable-decoder=vp9_mediacodec \
  --enable-decoder=vp8_mediacodec \
  --enable-demuxer=matroska \
  --enable-demuxer=mov \
  --enable-parser=hevc \
  --enable-parser=h264 \
  --enable-parser=av1 \
  --enable-parser=vp9 \
  --enable-parser=vp8 \
  --enable-parser=ac3 \
  --enable-parser=mlp \
  --enable-bsf=hevc_mp4toannexb \
  --enable-bsf=h264_mp4toannexb \
  --enable-bsf=av1_frame_split \
  --enable-bsf=vp9_superframe \
  --enable-protocol=file \
  --enable-protocol=pipe

echo "=== Enabled decoders check ==="
grep -E '^CONFIG_(HEVC|H264|LIBDAV1D|AV1|VP9|VP8|EAC3|TRUEHD).*_DECODER=yes' ffbuild/config.mak || true
if grep -q '^CONFIG_AV1_MEDIACODEC_DECODER=yes' ffbuild/config.mak; then
  echo "ERROR: av1_mediacodec must NOT be enabled for Snapdragon 695!" >&2
  exit 1
fi
if ! grep -q '^CONFIG_LIBDAV1D_DECODER=yes' ffbuild/config.mak; then
  echo "ERROR: libdav1d decoder must be enabled!" >&2
  exit 1
fi

echo "=== Enabled demuxers check ==="
grep -E '^CONFIG_.*_DEMUXER=yes' ffbuild/config.mak

echo "=== Verifying zero encoders and zero muxers ==="
if grep -q '^CONFIG_.*_ENCODER=yes' ffbuild/config.mak; then
  echo "ERROR: Unexpected encoder enabled!" >&2
  grep '^CONFIG_.*_ENCODER=yes' ffbuild/config.mak >&2
  exit 1
fi
if grep -q '^CONFIG_.*_MUXER=yes' ffbuild/config.mak; then
  echo "ERROR: Unexpected muxer enabled!" >&2
  grep '^CONFIG_.*_MUXER=yes' ffbuild/config.mak >&2
  exit 1
fi

make -j"$(nproc)"
make install

popd >/dev/null

# Compile Smart2K FFmpeg bridge wrapper
"${CC}" -O3 -fPIC -Wall -Wextra -Werror \
  -I"${PREFIX}/include" \
  -c "${SCRIPT_DIR}/ffmpeg_bridge.c" \
  -o "${WORK_DIR}/ffmpeg_bridge.o"

# Link FFmpeg static libraries + libdav1d.a + ffmpeg_bridge.o into a single standalone libffmpeg.so
# Note: Only FFmpeg's own components + dav1d live here; never combined with core/render/upscale.
"${CC}" -shared -o "${OUT_DIR}/libffmpeg.so" \
  -Wl,-soname,libffmpeg.so \
  -Wl,-Bsymbolic \
  -Wl,-z,max-page-size=16384 \
  -Wl,--no-undefined \
  -Wl,--whole-archive \
  "${WORK_DIR}/ffmpeg_bridge.o" \
  "${PREFIX}/lib/libavformat.a" \
  "${PREFIX}/lib/libavcodec.a" \
  "${PREFIX}/lib/libswscale.a" \
  "${PREFIX}/lib/libswresample.a" \
  "${PREFIX}/lib/libavutil.a" \
  -Wl,--no-whole-archive \
  "${PREFIX}/lib/libdav1d.a" \
  -lm -lz -llog -landroid -lmediandk -pthread -ldl

"${STRIP}" --strip-unneeded "${OUT_DIR}/libffmpeg.so"
echo "Single standalone libffmpeg.so built successfully: ${OUT_DIR}/libffmpeg.so"
ls -lh "${OUT_DIR}/libffmpeg.so"
