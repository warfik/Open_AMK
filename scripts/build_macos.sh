#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DO_PACKAGE=0
SKIP_TESTS=0
OSX_ARCH=""

for arg in "$@"; do
  case "$arg" in
    --package) DO_PACKAGE=1 ;;
    --skip-tests) SKIP_TESTS=1 ;;
    --arch=*) OSX_ARCH="${arg#--arch=}" ;;
    *) echo "Usage: $0 [--package] [--skip-tests] [--arch=arm64|x86_64]"; exit 2 ;;
  esac
done

if [[ -n "${OSX_ARCH}" ]]; then
  BUILD_DIR="${REPO_ROOT}/build/macos-release-${OSX_ARCH}"
else
  BUILD_DIR="${REPO_ROOT}/build/macos-release"
fi

if ! command -v cmake >/dev/null 2>&1; then
  echo "Error: cmake not found. Install prerequisites via Homebrew:"
  echo "  brew install cmake ninja qt"
  exit 1
fi

PREFIX_ARGS=()
if [[ -n "${CMAKE_PREFIX_PATH:-}" ]]; then
  PREFIX_ARGS=("-DCMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}")
elif [[ -d "/opt/homebrew/opt/qt" ]]; then
  PREFIX_ARGS=("-DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt")
elif [[ -d "/usr/local/opt/qt" ]]; then
  PREFIX_ARGS=("-DCMAKE_PREFIX_PATH=/usr/local/opt/qt")
fi

GEN_ARGS=()
if command -v ninja >/dev/null 2>&1; then
  GEN_ARGS=(-G Ninja)
fi

ARCH_ARGS=()
if [[ -n "${OSX_ARCH}" ]]; then
  ARCH_ARGS=("-DCMAKE_OSX_ARCHITECTURES=${OSX_ARCH}")
fi

BUILD_TESTS="ON"
if [[ "${SKIP_TESTS}" -eq 1 ]]; then
  BUILD_TESTS="OFF"
fi

cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" "${GEN_ARGS[@]}" "${PREFIX_ARGS[@]}" "${ARCH_ARGS[@]}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DOPENAMK_BUILD_TESTS="${BUILD_TESTS}" \
  -DOPENAMK_BUILD_RUNNER=ON

cmake --build "${BUILD_DIR}" --parallel

if [[ -n "${OSX_ARCH}" ]] && command -v lipo >/dev/null 2>&1; then
  ACTUAL_ARCH="$(lipo -archs "${BUILD_DIR}/OpenAMK.app/Contents/MacOS/OpenAMK")"
  echo "Verified OpenAMK Mach-O arch: ${ACTUAL_ARCH}"
  if [[ "${ACTUAL_ARCH}" != *"${OSX_ARCH}"* ]]; then
    echo "Error: expected architecture ${OSX_ARCH}, got ${ACTUAL_ARCH}"
    exit 1
  fi
fi

if [[ "${SKIP_TESTS}" -eq 0 ]]; then
  QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure
fi

if [[ "${DO_PACKAGE}" -eq 1 ]]; then
  mkdir -p "${REPO_ROOT}/dist"
  (cd "${BUILD_DIR}" && cpack -G DragNDrop -B "${REPO_ROOT}/dist")
  echo "DMG written to ${REPO_ROOT}/dist"
else
  # Ensure ad-hoc signature is valid for local Apple Silicon execution
  if command -v codesign >/dev/null 2>&1; then
    codesign --force --deep --sign - "${BUILD_DIR}/OpenAMK.app" >/dev/null 2>&1 || true
  fi
fi

echo "Build succeeded: ${BUILD_DIR}/OpenAMK.app"
