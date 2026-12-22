#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build/elbrus-release"
DO_PACKAGE=0
SKIP_TESTS=0
SYSROOT=""
CC_BIN="${CC:-}"
CXX_BIN="${CXX:-}"

for arg in "$@"; do
  case "$arg" in
    --package) DO_PACKAGE=1 ;;
    --skip-tests) SKIP_TESTS=1 ;;
    --sysroot=*) SYSROOT="${arg#--sysroot=}" ;;
    --cc=*) CC_BIN="${arg#--cc=}" ;;
    --cxx=*) CXX_BIN="${arg#--cxx=}" ;;
    *)
      echo "Usage: $0 [--package] [--skip-tests] [--sysroot=/path/to/e2k-sysroot] [--cc=lcc] [--cxx=l++]"
      exit 2
      ;;
  esac
done

if [[ -z "${CC_BIN}" ]]; then
  if command -v lcc >/dev/null 2>&1; then CC_BIN="$(command -v lcc)"
  elif command -v e2k-linux-lcc >/dev/null 2>&1; then CC_BIN="$(command -v e2k-linux-lcc)"
  else CC_BIN="cc"; fi
fi

if [[ -z "${CXX_BIN}" ]]; then
  if command -v l++ >/dev/null 2>&1; then CXX_BIN="$(command -v l++)"
  elif command -v e2k-linux-l++ >/dev/null 2>&1; then CXX_BIN="$(command -v e2k-linux-l++)"
  else CXX_BIN="c++"; fi
fi

GEN_ARGS=()
if command -v ninja >/dev/null 2>&1; then
  GEN_ARGS=(-G Ninja)
fi

BUILD_TESTS="ON"
if [[ "${SKIP_TESTS}" -eq 1 ]]; then
  BUILD_TESTS="OFF"
fi

EXTRA_CMAKE_ARGS=()
if [[ -n "${SYSROOT}" ]]; then
  SYSROOT="$(cd "${SYSROOT}" && pwd)"
  mkdir -p "${BUILD_DIR}"
  TOOLCHAIN_FILE="${BUILD_DIR}/e2k-toolchain.cmake"
  cat > "${TOOLCHAIN_FILE}" <<EOF
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR e2k)
set(CMAKE_C_COMPILER "${CC_BIN}")
set(CMAKE_CXX_COMPILER "${CXX_BIN}")
set(CMAKE_SYSROOT "${SYSROOT}")
set(CMAKE_FIND_ROOT_PATH "${SYSROOT}" "${SYSROOT}/usr")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(ENV{PKG_CONFIG_DIR} "")
set(ENV{PKG_CONFIG_LIBDIR} "${SYSROOT}/usr/lib64/pkgconfig:${SYSROOT}/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${SYSROOT}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--allow-shlib-undefined -Wl,-rpath-link,${SYSROOT}/usr/lib64:${SYSROOT}/lib64")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-Wl,--allow-shlib-undefined -Wl,-rpath-link,${SYSROOT}/usr/lib64:${SYSROOT}/lib64")
EOF
  EXTRA_CMAKE_ARGS+=(
    "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN_FILE}"
    "-DCMAKE_PREFIX_PATH=${SYSROOT}/usr;${SYSROOT}/usr/lib64/cmake"
    "-DX11_INCLUDE_DIR=${SYSROOT}/usr/include"
    "-DXCB_INCLUDE_DIR=${SYSROOT}/usr/include"
  )
  if command -v qemu-e2k-static >/dev/null 2>&1; then
    QEMU_WRAPPER="${BUILD_DIR}/run-e2k.sh"
    cat > "${QEMU_WRAPPER}" <<EOF
#!/usr/bin/env bash
exec "$(command -v qemu-e2k-static)" -E LD_LIBRARY_PATH="${SYSROOT}/usr/lib64:${SYSROOT}/lib64" -L "${SYSROOT}" "\$@"
EOF
    chmod +x "${QEMU_WRAPPER}"
    EXTRA_CMAKE_ARGS+=("-DCMAKE_CROSSCOMPILING_EMULATOR=${QEMU_WRAPPER}")
  fi
else
  EXTRA_CMAKE_ARGS+=(
    "-DCMAKE_C_COMPILER=${CC_BIN}"
    "-DCMAKE_CXX_COMPILER=${CXX_BIN}"
  )
fi

cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" "${GEN_ARGS[@]}" "${EXTRA_CMAKE_ARGS[@]}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DOPENAMK_BUILD_TESTS="${BUILD_TESTS}" \
  -DOPENAMK_BUILD_RUNNER=ON

cmake --build "${BUILD_DIR}" --parallel

if command -v file >/dev/null 2>&1; then
  file "${BUILD_DIR}/open_amk" "${BUILD_DIR}/open_amk_runner" || true
fi

if [[ "${SKIP_TESTS}" -eq 0 ]]; then
  QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure
fi

if [[ "${DO_PACKAGE}" -eq 1 ]]; then
  mkdir -p "${REPO_ROOT}/dist"
  (cd "${BUILD_DIR}" && cpack -B "${REPO_ROOT}/dist")
  echo "Elbrus (e2k) packages written to ${REPO_ROOT}/dist"
fi

echo "Build succeeded: ${BUILD_DIR}/open_amk (runner: ${BUILD_DIR}/open_amk_runner)"
