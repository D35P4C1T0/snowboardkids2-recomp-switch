#!/usr/bin/env sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_ROOT=$(CDPATH= cd -- "${SCRIPT_DIR}/.." && pwd)
SWITCH_DEPS_ROOT="${REPO_ROOT}/build/switch/deps"
BUILD_DIR="${REPO_ROOT}/build/switch/full"
NVK_ROOT="${SK2_SWITCH_NVK_ROOT:-${REPO_ROOT}/build/switch/nvk/source/nvk-switch}"

if [ -z "${DEVKITPRO:-}" ]; then
    echo "DEVKITPRO is not set. Install devkitA64/libnx and export DEVKITPRO." >&2
    exit 1
fi

if [ ! -f "${NVK_ROOT}/lib/libvulkan.a" ]; then
    echo "Packaged NVK not found at ${NVK_ROOT}. Run scripts/build-switch-nvk.sh first." >&2
    exit 1
fi

if command -v ninja >/dev/null 2>&1; then
    CMAKE_GENERATOR="Ninja"
else
    CMAKE_GENERATOR="Unix Makefiles"
fi

"${SCRIPT_DIR}/prepare-switch-dependencies.sh" "${SWITCH_DEPS_ROOT}"
"${SCRIPT_DIR}/generate-recompiled-code.sh"

cmake \
    -S "${REPO_ROOT}" \
    -B "${BUILD_DIR}" \
    -G "${CMAKE_GENERATOR}" \
    -DCMAKE_TOOLCHAIN_FILE="${DEVKITPRO}/cmake/Switch.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DSK2_SWITCH_DEPS_ROOT="${SWITCH_DEPS_ROOT}" \
    -DSK2_SWITCH_NVK_ROOT="${NVK_ROOT}" \
    -DSK2_HOST_FILE_TO_C="${REPO_ROOT}/build/tools/file-to-c/file_to_c" \
    -DSK2_HOST_N64RECOMP="${REPO_ROOT}/build/tools/n64recomp/N64Recomp"

if [ -n "${SK2_SWITCH_BUILD_JOBS:-}" ]; then
    cmake --build "${BUILD_DIR}" --target SnowboardKids2Recompiled_nro --parallel "${SK2_SWITCH_BUILD_JOBS}"
else
    cmake --build "${BUILD_DIR}" --target SnowboardKids2Recompiled_nro --parallel
fi

python3 "${SCRIPT_DIR}/package-switch.py"
