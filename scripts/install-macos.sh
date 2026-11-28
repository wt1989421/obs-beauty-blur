#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"
PLUGINS_DIR="${HOME}/Library/Application Support/obs-studio/plugins"

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" -j
codesign --force --deep --sign - "${BUILD_DIR}/obs-beauty-blur.plugin"

mkdir -p "${PLUGINS_DIR}"
rm -rf "${PLUGINS_DIR}/obs-beauty-blur.plugin"
cp -R "${BUILD_DIR}/obs-beauty-blur.plugin" "${PLUGINS_DIR}/obs-beauty-blur.plugin"

echo "Installed to: ${PLUGINS_DIR}/obs-beauty-blur.plugin"
echo "Restart OBS Studio to use '美颜与背景虚化 (Beauty & Blur)'."
