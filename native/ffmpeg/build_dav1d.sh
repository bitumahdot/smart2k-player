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
PREFIX="${2:-${WORK_DIR}/prefix-arm64-v8a}"
SRC_DIR="${WORK_DIR}/dav1d-${DAV1D_VERSION}"
ARCHIVE="${WORK_DIR}/dav1d-${DAV1D_VERSION}.tar.bz2"
BUILD_DIR="${WORK_DIR}/dav1d-build-arm64-v8a"
TOOLCHAIN="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64"

mkdir -p "${WORK_DIR}" "${PREFIX}"

if [[ ! -f "${ARCHIVE}" ]]; then
  echo "Downloading dav1d ${DAV1D_VERSION}..."
  curl -fsSL --retry 3 "${DAV1D_URL}" -o "${ARCHIVE}"
fi

echo "${DAV1D_SHA256}  ${ARCHIVE}" | sha256sum -c -

if [[ ! -d "${SRC_DIR}" ]]; then
  echo "Extracting dav1d ${DAV1D_VERSION}..."
  tar -xjf "${ARCHIVE}" -C "${WORK_DIR}"
fi

CROSS_FILE="${WORK_DIR}/dav1d-android-arm64.cross"
cat > "${CROSS_FILE}" <<EOF
[binaries]
c = ['${TOOLCHAIN}/bin/aarch64-linux-android${ANDROID_API}-clang']
cpp = ['${TOOLCHAIN}/bin/aarch64-linux-android${ANDROID_API}-clang++']
ar = '${TOOLCHAIN}/bin/llvm-ar'
strip = '${TOOLCHAIN}/bin/llvm-strip'
pkg-config = 'pkg-config'

[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'

[built-in options]
c_args = ['-O3', '-fPIC', '-DNDEBUG']
c_link_args = ['-Wl,-z,max-page-size=16384']
EOF

rm -rf "${BUILD_DIR}"
meson setup "${BUILD_DIR}" "${SRC_DIR}" \
  --cross-file "${CROSS_FILE}" \
  --prefix="${PREFIX}" \
  --libdir=lib \
  --default-library=static \
  --buildtype=release \
  -Dbitdepths="['8','16']" \
  -Denable_asm=true \
  -Denable_tools=false \
  -Denable_examples=false \
  -Denable_tests=false \
  -Denable_docs=false \
  -Dlogging=true

ninja -C "${BUILD_DIR}" -j"$(nproc)"
ninja -C "${BUILD_DIR}" install

if [[ ! -f "${PREFIX}/lib/libdav1d.a" ]]; then
  echo "ERROR: libdav1d.a was not produced." >&2
  exit 1
fi
echo "dav1d ${DAV1D_VERSION} static build complete: ${PREFIX}/lib/libdav1d.a"
