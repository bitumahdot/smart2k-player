#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT_DIR="${1:-${SCRIPT_DIR}/litert_headers}"

LITERT_VERSION="1.4.2"
LITERT_URL="https://dl.google.com/dl/android/maven2/com/google/ai/edge/litert/litert/${LITERT_VERSION}/litert-${LITERT_VERSION}.aar"
LITERT_SHA256="9b02cdf9db0a698b341b59e75c54ab8221d6304577cc43830d01024caf1fca74"

LITERT_GPU_URL="https://dl.google.com/dl/android/maven2/com/google/ai/edge/litert/litert-gpu/${LITERT_VERSION}/litert-gpu-${LITERT_VERSION}.aar"
LITERT_GPU_SHA256="8ab4874ed6d1e028e2e4640176c35af6e92fcec4d1d8fbbb12dd9a38196eb224"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT

mkdir -p "${OUT_DIR}"

echo "Downloading LiteRT ${LITERT_VERSION} headers..."
curl -fsSL --retry 3 "${LITERT_URL}" -o "${TMP_DIR}/litert.aar"
echo "${LITERT_SHA256}  ${TMP_DIR}/litert.aar" | sha256sum -c -

echo "Downloading LiteRT GPU delegate ${LITERT_VERSION} headers..."
curl -fsSL --retry 3 "${LITERT_GPU_URL}" -o "${TMP_DIR}/litert-gpu.aar"
echo "${LITERT_GPU_SHA256}  ${TMP_DIR}/litert-gpu.aar" | sha256sum -c -

unzip -qo "${TMP_DIR}/litert.aar" "headers/*" -d "${TMP_DIR}/l"
unzip -qo "${TMP_DIR}/litert-gpu.aar" "headers/*" -d "${TMP_DIR}/g"

rm -rf "${OUT_DIR}/tflite"
cp -r "${TMP_DIR}/l/headers/tflite" "${OUT_DIR}/tflite"
cp -r "${TMP_DIR}/g/headers/tflite/"* "${OUT_DIR}/tflite/"

if [[ ! -f "${OUT_DIR}/tflite/c/c_api.h" || ! -f "${OUT_DIR}/tflite/delegates/gpu/delegate.h" ]]; then
  echo "ERROR: Required LiteRT/TFLite C headers missing after extraction." >&2
  exit 1
fi
echo "Extracted pinned LiteRT ${LITERT_VERSION} C & GPU delegate headers to ${OUT_DIR}"
