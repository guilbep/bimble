#!/usr/bin/env bash
# An .ico from PNG files (ticket WINAPP): each PNG stored as it is (an icon may hold PNG images since Windows Vista), its
# size read from its IHDR. For bimble.rc: native/windows/ico.sh out.ico ../packaging/icon-32.png ... (256 at most).
set -euo pipefail
out=$1
shift
le16() { printf "\\x$(printf %02x $(($1 & 255)))\\x$(printf %02x $((($1 >> 8) & 255)))"; }
le32() { le16 $(($1 & 65535)); le16 $((($1 >> 16) & 65535)); }
be32() { od -An -tu1 -j "$2" -N4 "$1" | awk '{print ($1 * 16777216) + ($2 * 65536) + ($3 * 256) + $4}'; }
n=$#
off=$((6 + 16 * n))
{
    le16 0; le16 1; le16 "$n"
    for p in "$@"; do
        w=$(be32 "$p" 16) h=$(be32 "$p" 20) sz=$(wc -c < "$p" | tr -d ' ')
        ((w <= 256 && h <= 256)) || { echo "FAIL ico.sh: $p is ${w}x$h (256 at most)" >&2; exit 1; }
        printf "\\x$(printf %02x $((w & 255)))\\x$(printf %02x $((h & 255)))\\x00\\x00"
        le16 1; le16 32; le32 "$sz"; le32 "$off"
        off=$((off + sz))
    done
    cat "$@"
} > "$out"
