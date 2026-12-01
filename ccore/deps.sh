#!/usr/bin/env bash
# The boolean kernel of the C core (ADR 0068, 0069): manifold's C binding (manifoldc), static,
# in out/deps/manifold/ (include/manifold/*.h, lib/libmanifoldc.a libmanifold.a libClipper2.a,
# and lib/libmanifoldc.so for tcc, which cannot link C++ static archives). Nothing is committed:
# vendor/manifold/SOURCE records the pinned version and the licence.
#   deps.sh            clone the pinned tag, check its commit (MANIFOLD_COMMIT; Clipper2's after
#                      the configure: CLIPPER2_COMMIT), and build it with cmake (the options of the
#                      manifold-csg-sys crate Rust uses: no TBB, static, C binding on; SIZE1: one
#                      section per function, so build.sh release's --gc-sections drops the unused
#                      ones: the kernel 1.13 MB -> 0.41 MB in the program). Minutes.
#   MANIFOLD_DIR=<dir> deps.sh
#                      no build: take the libraries of an existing build. <dir> is the `out`
#                      directory of the manifold-csg-sys crate's cargo build (build/ and
#                      manifold-src/ inside), or a manifold source tree with its cmake build in
#                      <dir>/build.
# Sourced (build.sh, test/run.sh): defines kernel_setup, which imports $MANIFOLD_DIR when set (as
# above, only when it changed) and sets KFLAGS (compile), KLINK_CLANG and KLINK_TCC (link) and
# HAVE_KERNEL=1 when out/deps/manifold is usable; else the arrays stay empty (HAVE_KERNEL=0) and the core builds without a kernel
# (openings and boolean results drawn uncut, with a warning). CC_NO_KERNEL=1 forces that.
# macOS (ticket MAC1): no shared library (only tcc needs it, and macOS builds with clang), so
# KLINK_TCC stays empty there; clang links libc++, not libstdc++. CMAKE_OSX_ARCHITECTURES (cmake
# reads it from the environment) builds manifold for another arch, as release.yml does.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/portable.sh"

MANIFOLD_TAG=v3.5.3 # manifold-csg-sys 3.5.105 (build.rs MANIFOLD_VERSION)
# FIXDOC: the commit the tag named on 26 Nov 2026 (`git ls-remote https://github.com/elalish/manifold
# refs/tags/v3.5.3`): a tag can move, the clone must be this commit or deps.sh stops.
MANIFOLD_COMMIT=0edd9d54876f3135e431575214dd6d8a72866fee
# Clipper2 is fetched by manifold's cmake (cmake/manifoldDeps.cmake, FetchContent_Declare with
# GIT_TAG pinned to this commit at MANIFOLD_COMMIT). Checked after the configure: another commit
# (a changed manifold, a FETCHCONTENT_SOURCE_DIR_CLIPPER2 from the environment) stops deps.sh.
CLIPPER2_COMMIT=46f639177fe418f9689e8ddb74f08a870c71f5b4
MANIFOLD_URL=https://github.com/elalish/manifold.git
DEPS_OUT=out/deps/manifold

# deps_fetch <src dir>: the pinned manifold source in <src dir> (cloned when missing), its HEAD
# checked against MANIFOLD_COMMIT.
deps_fetch() {
    local src=$1 head
    [[ -d $src/.git ]] || git clone --depth 1 --branch "$MANIFOLD_TAG" "$MANIFOLD_URL" "$src"
    head=$(git -C "$src" rev-parse HEAD)
    if [[ $head != "$MANIFOLD_COMMIT" ]]; then
        echo "deps.sh: $src is manifold $head, not the pinned $MANIFOLD_COMMIT ($MANIFOLD_TAG):" \
            "the tag moved, or an older clone; delete $src and run deps.sh again" >&2
        return 1
    fi
    echo "manifold $MANIFOLD_TAG at $head (pinned)"
}

# deps_check_clipper2 <cmake build dir>: the Clipper2 that cmake fetched is CLIPPER2_COMMIT.
deps_check_clipper2() {
    local c=$1/_deps/clipper2-src head
    head=$(git -C "$c" rev-parse HEAD 2> /dev/null) || {
        echo "deps.sh: no git checkout of Clipper2 in $c: cannot check its commit" >&2
        return 1
    }
    if [[ $head != "$CLIPPER2_COMMIT" ]]; then
        echo "deps.sh: Clipper2 in $c is $head, not the pinned $CLIPPER2_COMMIT" >&2
        return 1
    fi
    echo "Clipper2 at $head (pinned)"
}

# deps_import <cmake build dir> <source tree>: copy the libraries and the header, make the .so
# (not on macOS: see the header).
deps_import() {
    local b=$1 s=$2 d=$DEPS_OUT
    local libs=("$b/bindings/c/libmanifoldc.a" "$b/src/libmanifold.a" "$b/_deps/clipper2-build/libClipper2.a")
    local stamp
    stamp=$(file_sig "${libs[@]}" "$s/bindings/c/include/manifold/manifoldc.h" | sha1_16)
    [[ -f $d/stamp && $(cat "$d/stamp") == "$stamp" ]] && return 0
    rm -rf "$d"
    mkdir -p "$d/lib" "$d/include/manifold"
    cp "${libs[@]}" "$d/lib/"
    cp "$s"/bindings/c/include/manifold/*.h "$d/include/manifold/"
    # One shared library for tcc (the static ones were built with -fPIC). Not on Windows (WIN1): no tcc there.
    if [[ $CC_OS == Darwin ]]; then
        clang++ -dynamiclib -o "$d/lib/libmanifoldc.dylib" -install_name @rpath/libmanifoldc.dylib \
            -Wl,-force_load,"$d/lib/libmanifoldc.a" "$d/lib/libmanifold.a" "$d/lib/libClipper2.a"
    elif [[ $CC_OS != Windows ]]; then
        clang++ -shared -o "$d/lib/libmanifoldc.so" -Wl,--whole-archive "$d/lib/libmanifoldc.a" -Wl,--no-whole-archive \
            "$d/lib/libmanifold.a" "$d/lib/libClipper2.a" -lm
    fi
    echo "$stamp" > "$d/stamp"
}

# deps_from_dir <dir>: 0 when <dir> holds a manifold build (either layout), imported.
deps_from_dir() {
    local m=$1
    if [[ -f $m/build/bindings/c/libmanifoldc.a && -d $m/manifold-src/bindings/c/include ]]; then
        deps_import "$m/build" "$m/manifold-src"
    elif [[ -f $m/build/bindings/c/libmanifoldc.a && -d $m/bindings/c/include ]]; then
        deps_import "$m/build" "$m"
    else
        return 1
    fi
}

kernel_setup() {
    KFLAGS=() KLINK_CLANG=() KLINK_TCC=() HAVE_KERNEL=0
    [[ ${CC_NO_KERNEL:-0} == 1 ]] && return 0
    if [[ -n ${MANIFOLD_DIR:-} ]] && ! deps_from_dir "$MANIFOLD_DIR"; then
        echo "  MANIFOLD_DIR=$MANIFOLD_DIR holds no manifold C binding build (ignored)" >&2
    fi
    local d=$DEPS_OUT
    [[ -f $d/lib/libmanifoldc.a && -f $d/include/manifold/manifoldc.h ]] || return 0
    [[ $CC_OS == Darwin || $CC_OS == Windows || -f $d/lib/libmanifoldc.so ]] || return 0
    local abs cxx=-lstdc++
    abs=$(cd "$d" && pwd)
    # (macOS: a kernel imported before deps.sh made the .dylib has none; tcc needs it, so it is made here, once)
    if [[ $CC_OS == Darwin && ! -f $d/lib/libmanifoldc.dylib ]]; then
        clang++ -dynamiclib -o "$d/lib/libmanifoldc.dylib" -install_name @rpath/libmanifoldc.dylib \
            -Wl,-force_load,"$d/lib/libmanifoldc.a" "$d/lib/libmanifold.a" "$d/lib/libClipper2.a" || true
    fi
    [[ $CC_OS == Darwin || $CC_OS == Windows ]] && cxx=-lc++ # WIN1: MSYS2 CLANG64's C++ library is libc++
    KFLAGS=(-DCC_HAVE_MANIFOLD -isystem "$abs/include") HAVE_KERNEL=1
    KLINK_CLANG=("$abs/lib/libmanifoldc.a" "$abs/lib/libmanifold.a" "$abs/lib/libClipper2.a" "$cxx" -lm)
    # (tcc links the shared library: Linux's .so, macOS's .dylib when deps.sh made it; Windows has no tcc)
    [[ -f $d/lib/libmanifoldc.so || -f $d/lib/libmanifoldc.dylib ]] && KLINK_TCC=("-L$abs/lib" -lmanifoldc "-Wl,-rpath=$abs/lib")
    return 0
}

deps_main() {
    cd "$(dirname "$0")"
    if [[ -n ${MANIFOLD_DIR:-} ]]; then
        deps_from_dir "$MANIFOLD_DIR" || { echo "MANIFOLD_DIR=$MANIFOLD_DIR: no manifold build there" >&2; exit 1; }
        echo "manifold imported from MANIFOLD_DIR into $DEPS_OUT"
        return
    fi
    local src=out/deps/src/manifold bld=out/deps/build/manifold
    deps_fetch "$src" || exit 1
    local cxxflags="-ffunction-sections -fdata-sections"
    # WIN2: MSYS2 CLANG64's libc++ (LLVM 23) no longer includes <iterator> and <istream> through
    # other headers: Clipper2 uses std::back_inserter, manifold's headers std::istream without
    # them (the probe of run 45726496943; zig's libc++ with -D_LIBCPP_REMOVE_TRANSITIVE_INCLUDES
    # fails the same way, and builds with these two).
    [[ $CC_OS == Windows ]] && cxxflags+=" -include iterator -include istream"
    cmake -S "$src" -B "$bld" -DCMAKE_BUILD_TYPE=Release -DMANIFOLD_TEST=OFF -DMANIFOLD_PYBIND=OFF \
        -DMANIFOLD_JSBIND=OFF -DMANIFOLD_CBIND=ON -DMANIFOLD_CROSS_SECTION=ON -DMANIFOLD_USE_BUILTIN_CLIPPER2=ON \
        -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DMANIFOLD_PAR=OFF \
        "-DCMAKE_C_FLAGS=-ffunction-sections -fdata-sections" "-DCMAKE_CXX_FLAGS=$cxxflags" \
        ${CMAKE_OSX_ARCHITECTURES:+"-DCMAKE_OSX_ARCHITECTURES=$CMAKE_OSX_ARCHITECTURES"}
    deps_check_clipper2 "$bld" || exit 1
    cmake --build "$bld" -j "${JOBS:-2}"
    deps_import "$bld" "$src"
    echo "manifold $MANIFOLD_TAG built into $DEPS_OUT"
}

if [[ ${BASH_SOURCE[0]} == "$0" ]]; then deps_main "$@"; fi
