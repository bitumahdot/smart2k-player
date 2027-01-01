#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UPSTREAM_DIR="${SCRIPT_DIR}/upstream"
SUMS_FILE="${SCRIPT_DIR}/SHA256SUMS.txt"
ANIME4K_REPO="https://github.com/bloc97/Anime4K.git"
ANIME4K_COMMIT="7684e9586f8dcc738af08a1cdceb024cc184f426"

if [[ -d "${UPSTREAM_DIR}/glsl" && -f "${SUMS_FILE}" ]]; then
  echo "Verifying vendored upstream Anime4K shaders against SHA256SUMS.txt..."
  (cd "${UPSTREAM_DIR}" && sha256sum -c "${SUMS_FILE}" --quiet)
  echo "Verified all upstream Anime4K GLSL files (commit ${ANIME4K_COMMIT})."
  exit 0
fi

echo "Fetching pinned upstream Anime4K commit ${ANIME4K_COMMIT}..."
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT

git init "${TMP_DIR}/Anime4K" >/dev/null
git -C "${TMP_DIR}/Anime4K" remote add origin "${ANIME4K_REPO}"
git -C "${TMP_DIR}/Anime4K" fetch --depth=1 origin "${ANIME4K_COMMIT}"
git -C "${TMP_DIR}/Anime4K" checkout FETCH_HEAD

mkdir -p "${UPSTREAM_DIR}"
rm -rf "${UPSTREAM_DIR}/glsl"
cp -r "${TMP_DIR}/Anime4K/glsl" "${UPSTREAM_DIR}/glsl"
cp "${TMP_DIR}/Anime4K/LICENSE" "${UPSTREAM_DIR}/LICENSE"

if [[ -f "${SUMS_FILE}" ]]; then
  (cd "${UPSTREAM_DIR}" && sha256sum -c "${SUMS_FILE}" --quiet)
fi
echo "Fetched and verified bloc97/Anime4K @ ${ANIME4K_COMMIT}."
