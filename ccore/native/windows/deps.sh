#!/usr/bin/env bash
# The Windows app's libraries, built from source at pinned commits into one prefix, all STATIC (ticket WINAPP, ADR 0089),
# as native/macos/deps.sh: bimble.exe carries no DLL of ours (only Windows' own), so the zip is one executable.
#   SDL 3      ci/sdl3.sh (the Linux and macOS pin; static: Win32 video, the Direct3D 12 and Vulkan GPU backends)
#   brotli     WOFF2's compression (the lab's fonts are WOFF2: FreeType reads them through brotli, as elsewhere)
#   FreeType   ImGui's font rasteriser, the same as Linux and macOS: the same text. No zlib, PNG, bzip2 or HarfBuzz.
#   native/windows/deps.sh <prefix>     then PKG_CONFIG_PATH=<prefix>/lib/pkgconfig (native/build.sh reads --static)
# On Windows under MSYS2 CLANG64 (clang, cmake, Ninja), or cross from Linux with llvm-mingw:
#   WIN_CROSS=x86_64-w64-mingw32 native/windows/deps.sh <prefix>   (x86_64-w64-mingw32-clang on PATH; a CMake toolchain
#   file is written into the prefix and used through CMAKE_TOOLCHAIN_FILE)
# Licences: SDL zlib, brotli MIT, FreeType FTL (licences/ in the zip: build.sh release).
set -euo pipefail
prefix=${1:?usage: native/windows/deps.sh <prefix>}
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd) # relative to the caller's folder, before the cd below
cd "$(dirname "$0")/../.."
BROTLI=db24a98aed38a16de78cc05ca15cdd8dc2a0d92d   # google/brotli v1.2.1 (the macOS pin)
FREETYPE=0a0221a1347e2f1e07c395263540026e9a0aa7c7 # freetype/freetype VER-2-14-3 (the macOS pin)
gen=()
command -v ninja > /dev/null && gen=(-G Ninja)
if [[ -n ${WIN_CROSS:-} ]]; then
    tc=$prefix/mingw-toolchain.cmake
    cat > "$tc" << TC
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $WIN_CROSS-clang)
set(CMAKE_CXX_COMPILER $WIN_CROSS-clang++)
set(CMAKE_RC_COMPILER $WIN_CROSS-windres)
set(CMAKE_FIND_ROOT_PATH $prefix)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
TC
    export CMAKE_TOOLCHAIN_FILE=$tc SDL3_STATIC=1
fi
export CMAKE_GENERATOR=${CMAKE_GENERATOR:-${gen[1]:-}}
[[ -n $CMAKE_GENERATOR ]] || unset CMAKE_GENERATOR
j=$(nproc 2> /dev/null || echo 4)
work=$(mktemp -d "${TMPDIR:-/tmp}/windeps.XXXXXX")
trap 'rm -rf "$work"' EXIT
fetch() { # dir url commit
    git -C "$work" init -q "$1"
    git -C "$work/$1" remote add origin "$2"
    git -C "$work/$1" fetch -q --depth 1 origin "$3"
    git -C "$work/$1" checkout -q FETCH_HEAD
    [[ $(git -C "$work/$1" rev-parse HEAD) == "$3" ]] || { echo "FAIL native/windows/deps.sh: $1 is not $3" >&2; exit 1; }
}
cm() { # name src build-dir cmake-args...
    local n=$1 s=$2 b=$3
    shift 3
    cmake -S "$s" -B "$b" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$prefix" \
        -DBUILD_SHARED_LIBS=OFF "$@" > "$work/$n.log" 2>&1 || { tail -60 "$work/$n.log" >&2; exit 1; }
    cmake --build "$b" -j "$j" >> "$work/$n.log" 2>&1 || { tail -80 "$work/$n.log" >&2; exit 1; }
    cmake --install "$b" >> "$work/$n.log" 2>&1 || { tail -40 "$work/$n.log" >&2; exit 1; }
}
ci/sdl3.sh "$prefix"
fetch brotli https://github.com/google/brotli.git "$BROTLI"
cm brotli "$work/brotli" "$work/brotli-build" -DBROTLI_DISABLE_TESTS=ON -DBROTLI_BUILD_TOOLS=OFF
fetch freetype https://github.com/freetype/freetype.git "$FREETYPE"
cm freetype "$work/freetype" "$work/freetype-build" -DFT_REQUIRE_BROTLI=ON -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON \
    -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON
export PKG_CONFIG_PATH=$prefix/lib/pkgconfig PKG_CONFIG_LIBDIR=$prefix/lib/pkgconfig
for l in sdl3 freetype2; do
    printf 'native/windows/deps.sh: %-9s %s  %s\n' "$l" "$(pkg-config --modversion "$l")" "$(pkg-config --static --libs "$l" | tr '\n' ' ')"
done
ls -l "$prefix"/lib/*.a
echo "native/windows/deps.sh: x86_64, static, in $prefix (brotli ${BROTLI:0:10}, FreeType ${FREETYPE:0:10})"
