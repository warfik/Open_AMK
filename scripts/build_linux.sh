#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build/linux-release"
DO_PACKAGE=0
SKIP_TESTS=0

for arg in "$@"; do
  case "$arg" in
    --package) DO_PACKAGE=1 ;;
    --skip-tests) SKIP_TESTS=1 ;;
    *) echo "Usage: $0 [--package] [--skip-tests]"; exit 2 ;;
  esac
done

if ! command -v cmake >/dev/null 2>&1; then
  echo "Error: cmake not found."
  echo "  Ubuntu/Debian: sudo apt update && sudo apt install -y build-essential cmake ninja-build qt6-base-dev libx11-dev libxtst-dev libxcb1-dev"
  echo "  Fedora:        sudo dnf install -y gcc-c++ cmake ninja-build qt6-qtbase-devel libX11-devel libXtst-devel libxcb-devel"
  echo "  Arch Linux:    sudo pacman -S --needed base-devel cmake ninja qt6-base libx11 libxtst libxcb"
  exit 1
fi

GEN_ARGS=()
if command -v ninja >/dev/null 2>&1; then
  GEN_ARGS=(-G Ninja)
fi

cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" "${GEN_ARGS[@]}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DOPENAMK_BUILD_TESTS=ON \
  -DOPENAMK_BUILD_RUNNER=ON

cmake --build "${BUILD_DIR}" --parallel

if [[ "${SKIP_TESTS}" -eq 0 ]]; then
  QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure
fi

if [[ "${DO_PACKAGE}" -eq 1 ]]; then
  mkdir -p "${REPO_ROOT}/dist"
  (cd "${BUILD_DIR}" && cpack -B "${REPO_ROOT}/dist")
  echo "Packages written to ${REPO_ROOT}/dist"
fi

echo "Build succeeded: ${BUILD_DIR}/open_amk (runner: ${BUILD_DIR}/open_amk_runner)"
