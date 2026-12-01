#!/usr/bin/env bash
# Installs binaryen (wasm-opt) at a pinned release into <prefix>: ccore/ci/binaryen.sh <prefix>
# ccore/ci/binaryen.sh --version prints the pinned version (the workflow's cache key).
# Why (ticket K2): `build.sh wasm-view` runs wasm-opt after the link, and the byte budget (first 400,000, now 1,000,000) of
# ccore-view.wasm (ADR 0069) holds only with it: 426,434 bytes without it, 353,477 with it (clang
# 21.1, results/wasm-size.md). The first CI run had no wasm-opt (426,448 bytes, FAIL); the dev
# machine had one that clang ran without saying so. Ubuntu 26.04 ships binaryen 120; the pin is the
# dev machine's (Arch's binaryen 130), so CI and builders optimise alike. The release tarball is
# checked against its sha256 below (from the release's .sha256 files).
set -euo pipefail
BINARYEN_VERSION=130
if [[ ${1:-} == --version ]]; then echo "$BINARYEN_VERSION"; exit 0; fi
[[ $# -eq 1 ]] || { echo "usage: $0 <prefix> | --version" >&2; exit 2; }
prefix=$1
# (a case, not an associative array: macOS's /bin/bash is 3.2)
case $(uname -m)-$(uname -s) in
    x86_64-Linux) arch=x86_64-linux sum=0a18362361ad05465118cd8eeb72edaeec89de6894bc283576ef4e07aa3babcc ;;
    aarch64-Linux) arch=aarch64-linux sum=e6ae6e09ac40f4e14bc5be6f687c58e2995c84170013975fa641809dd3b480a0 ;;
    arm64-Darwin) arch=arm64-macos sum=79d3ab9f417d9e215f15f598f523d001a7d9ac1e59367e5c869fbdabd1cba72e ;;
    x86_64-Darwin) arch=x86_64-macos sum=d3e2d1235b70c93c54b52eabc1625ea960965152218754f1f4eeb0f873c48e03 ;;
    *) arch=$(uname -m)-$(uname -s) sum= ;;
esac
[[ -n $sum ]] || { echo "binaryen.sh: no pinned tarball for $arch" >&2; exit 1; }
name=binaryen-version_$BINARYEN_VERSION-$arch.tar.gz
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fsSL --retry 3 -o "$tmp/$name" \
    "https://github.com/WebAssembly/binaryen/releases/download/version_$BINARYEN_VERSION/$name"
got=$( (sha256sum "$tmp/$name" 2> /dev/null || shasum -a 256 "$tmp/$name") | cut -d' ' -f1) # (macOS: shasum)
[[ $got == "$sum" ]] || { echo "binaryen.sh: $name: sha256 $got, expected $sum" >&2; exit 1; }
tar -xzf "$tmp/$name" -C "$tmp"
mkdir -p "$prefix"
cp -R "$tmp/binaryen-version_$BINARYEN_VERSION"/. "$prefix"/
"$prefix/bin/wasm-opt" --version
