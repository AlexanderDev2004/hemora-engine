#!/bin/bash
# Regenerates the editor bitmap font atlas (examples/editor/assets/font.png).
# 95 printable ASCII glyphs (32..126) in a 16x6 grid of 8x16 pixel cells.
# Glyphs are drawn with a shared baseline (y=12) so caps, x-height, and descenders align.
set -euo pipefail
cd "$(dirname "$0")/.."
out="examples/editor/assets/font.png"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$(dirname "$out")"

for i in $(seq 32 126); do
    hex=$(printf '%02x' "$i")
    ch=$(printf "\\x$hex")
    magick -size 8x16 xc:none -font DejaVu-Sans-Mono -pointsize 13 -fill white \
        -draw "text 0,12 '$ch'" "$tmp/c_$hex.png"
done

magick montage "$tmp"/c_*.png -tile 16x6 -geometry +0+0 -background none "$out"
echo "wrote $out (128x96, 16x6 cells of 8x16)"
