#!/bin/sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_ROOT=$(CDPATH= cd -- "${SCRIPT_DIR}/.." && pwd)
BUILD_DIR="${REPO_ROOT}/build/bsd-release"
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
  echo "  FreeBSD: sudo pkg install -y cmake ninja pkgconf qt6-base qt6-base_sqldriver-sqlite libX11 libXtst libxcb libXfixes mesa-libs"
  echo "  OpenBSD: doas pkg_add cmake ninja qt6-qtbase"
  exit 1
fi

GEN_ARG=""
if command -v ninja >/dev/null 2>&1; then
  GEN_ARG="-GNinja"
fi

BUILD_TESTS="ON"
if [ "${SKIP_TESTS}" -eq 1 ]; then
  BUILD_TESTS="OFF"
fi

# shellcheck disable=SC2086
cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" ${GEN_ARG} \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="/usr/local" \
  -DOPENAMK_BUILD_TESTS="${BUILD_TESTS}" \
  -DOPENAMK_BUILD_RUNNER=ON

cmake --build "${BUILD_DIR}" --parallel

if [ "${SKIP_TESTS}" -eq 0 ]; then
  QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure
fi

if [ "${DO_PACKAGE}" -eq 1 ]; then
  mkdir -p "${REPO_ROOT}/dist"
  (cd "${BUILD_DIR}" && cpack -G TGZ -B "${REPO_ROOT}/dist")
  echo "BSD package written to ${REPO_ROOT}/dist"
fi

echo "Build succeeded: ${BUILD_DIR}/open_amk (runner: ${BUILD_DIR}/open_amk_runner)"
