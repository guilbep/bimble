#!/usr/bin/env bash
# The DirectX Shader Compiler at a pinned release (ticket WINAPP, ADR 0089), for `native/build.sh shaders --dxil`: the DXIL
# that SDL's Direct3D 12 backend takes, compiled from the HLSL that SDL_shadercross (native/macos/shadercross.sh)
# transpiles from the committed SPIR-V, the steps shadercross's own DXIL path takes (SPIRV-Cross, shader model 6.0, then
# dxc -E main -T vs_6_0 | ps_6_0 | cs_6_0). Microsoft's Linux x86_64 build: dxc with libdxcompiler.so and libdxil.so, the
# validator that signs the container (Direct3D 12 refuses an unsigned one). Only to CHANGE a shader: the DXIL is
# committed (native/shaders/gen/*.dxil.h), the Windows build needs no shader tool. Arch Linux ARM's aarch64 package
# (1.10.2605) asserts on any shader (measured 28 Nov 2026), so the DXIL is made on an x86_64 Linux machine (winapp.yml).
#   native/windows/dxc.sh [prefix]     download, check (sha256), unpack (default prefix: out/native/dxc)
#   native/windows/dxc.sh --version    the version string written in each .dxil.h's second line
# Licence: DXC is University of Illinois/NCSA (LICENSE.TXT in the release).
set -euo pipefail
cd "$(dirname "$0")/../.."
TAG=v1.9.2609
FILE=linux_dxc_2026_09_28.x86_x64.tar.gz
SUM=96faadc7f5c282d2ffda49804beb4c3ee38127bc252b723234e3c5cdf7aa39a1
VERSION="DXC ${TAG#v} (Microsoft's $FILE)"
if [[ ${1:-} == --version ]]; then echo "$VERSION"; exit 0; fi
prefix=${1:-out/native/dxc}
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd)
if [[ -x $prefix/bin/dxc && "$(cat "$prefix/VERSION" 2> /dev/null)" == "$VERSION" ]]; then echo "dxc: $VERSION in $prefix"; exit 0; fi
[[ $(uname -s) == Linux && $(uname -m) == x86_64 ]] || { echo "FAIL native/windows/dxc.sh: Microsoft's build is for Linux x86_64 (this is $(uname -s) $(uname -m))" >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/dxc.XXXXXX")
trap 'rm -rf "$work"' EXIT
curl -fsSL -o "$work/$FILE" "https://github.com/microsoft/DirectXShaderCompiler/releases/download/$TAG/$FILE"
got=$(sha256sum "$work/$FILE" | cut -c1-64)
[[ $got == "$SUM" ]] || { echo "FAIL native/windows/dxc.sh: $FILE sha256 $got, expected $SUM" >&2; exit 1; }
tar -xzf "$work/$FILE" -C "$prefix"
echo "$VERSION" > "$prefix/VERSION"
echo "dxc: $VERSION in $prefix"
