#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION="1.0.0"
ARCH="$(uname -m)"
BUILD_DIR="${ROOT_DIR}/build"
DIST_DIR="${ROOT_DIR}/dist"
STAGE_DIR="${BUILD_DIR}/pkg-stage"

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" -j
codesign --force --deep --sign - "${BUILD_DIR}/obs-beauty-blur.plugin"

rm -rf "${STAGE_DIR}"
mkdir -p "${STAGE_DIR}" "${DIST_DIR}"
cp -R "${BUILD_DIR}/obs-beauty-blur.plugin" "${STAGE_DIR}/obs-beauty-blur.plugin"

pkgbuild \
  --root "${STAGE_DIR}" \
  --identifier "com.custom.obs-beauty-blur" \
  --version "${VERSION}" \
  --install-location "/Library/Application Support/obs-studio/plugins" \
  "${BUILD_DIR}/obs-beauty-blur-component.pkg"

OUT_PKG="${DIST_DIR}/OBS-Beauty-Blur-${VERSION}-macOS-${ARCH}.pkg"

productbuild \
  --distribution "${ROOT_DIR}/installer/macos/distribution.xml" \
  --resources "${ROOT_DIR}/installer/macos" \
  --package-path "${BUILD_DIR}" \
  "${OUT_PKG}"

rm -rf "${STAGE_DIR}" "${BUILD_DIR}/obs-beauty-blur-component.pkg"
echo "Created macOS installer: ${OUT_PKG}"
