#!/usr/bin/env bash
# SDL 3 at a pinned release, built from source into a prefix (ticket NUI1: the native app needs SDL >= 3.4,
# which Ubuntu's runners do not package). For CI (the jobs ccore-native and ccore-release cache the prefix
# by this file's hash) and for a machine without a recent SDL 3:
#   ccore/ci/sdl3.sh <prefix>          builds and installs (then PKG_CONFIG_PATH=<prefix>/lib/pkgconfig,
#                                      LD_LIBRARY_PATH=<prefix>/lib)
#   ccore/ci/sdl3.sh --commit          prints the pin
# The video drivers built: offscreen, X11 and Wayland when their headers are there; the GPU API's Vulkan
# backend (SDL loads libvulkan at run time). macOS: Cocoa and offscreen, the Metal backend, static. zlib licence
# (LICENSE.txt in the sources).
set -euo pipefail
TAG=release-3.4.18
COMMIT=829a65d769d935c4852f8159e964312c0957260a
if [[ ${1:-} == --commit ]]; then echo "$TAG $COMMIT"; exit 0; fi
prefix=${1:?usage: ci/sdl3.sh <prefix> | --commit}
work=$(mktemp -d "${TMPDIR:-/tmp}/sdl3.XXXXXX")
trap 'rm -rf "$work"' EXIT
git -C "$work" init -q src
git -C "$work/src" remote add origin https://github.com/libsdl-org/SDL.git
git -C "$work/src" fetch -q --depth 1 origin "$COMMIT"
git -C "$work/src" checkout -q FETCH_HEAD
[[ $(git -C "$work/src" rev-parse HEAD) == "$COMMIT" ]] || { echo "FAIL ci/sdl3.sh: not $COMMIT" >&2; exit 1; }
# MACAPP (ADR 0088): on macOS a static library (bimble.app carries no dylib), for CMAKE_OSX_ARCHITECTURES and
# MACOSX_DEPLOYMENT_TARGET (CMake reads both from the environment; native/macos/deps.sh sets them). Windows: Win32 video,
# the GPU API's Direct3D 12 and Vulkan backends, the offscreen driver.
kind=(-DSDL_SHARED=ON -DSDL_STATIC=OFF)
[[ $(uname -s) == Darwin ]] && kind=(-DSDL_SHARED=OFF -DSDL_STATIC=ON)
# WINAPP (ADR 0089): static on Windows too (bimble.exe carries no SDL3.dll): MSYS2's uname, or SDL3_STATIC=1 when
# cross-compiling (CMAKE_TOOLCHAIN_FILE from the environment: native/windows/deps.sh)
case $(uname -s) in MINGW* | MSYS* | CLANG* | UCRT* | CYGWIN*) kind=(-DSDL_SHARED=OFF -DSDL_STATIC=ON) ;; esac
[[ ${SDL3_STATIC:-} == 1 ]] && kind=(-DSDL_SHARED=OFF -DSDL_STATIC=ON)
# WINAPP: SDL3_CMAKE_ARGS, more CMake flags (winapp.yml's dxil job: -DSDL_UNIX_CONSOLE_BUILD=ON, SDL for a tool, no windows)
extra=()
[[ -n ${SDL3_CMAKE_ARGS:-} ]] && read -r -a extra <<< "$SDL3_CMAKE_ARGS"
cmake -S "$work/src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    "${kind[@]}" ${extra[@]+"${extra[@]}"} -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL_TESTS=OFF \
    -DSDL_X11_XTEST=OFF -DSDL_AUDIO=OFF -DSDL_CAMERA=OFF -DSDL_JOYSTICK=OFF -DSDL_HAPTIC=OFF -DSDL_SENSOR=OFF > "$work/cmake.log" 2>&1 ||
    { tail -60 "$work/cmake.log" >&2; exit 1; }
cmake --build "$work/build" -j "$(nproc 2> /dev/null || sysctl -n hw.ncpu)" > "$work/build.log" 2>&1 || { tail -80 "$work/build.log" >&2; exit 1; }
cmake --install "$work/build" > /dev/null
echo "sdl3: $TAG ($COMMIT) in $prefix"
