#!/bin/sh
# Regenerates cf_font_16.c, cf_font_20.c and cf_font_28.c: the glyphs "·" (U+00B7), "…" (U+2026) and "→" (U+2192),
# which LVGL's built-in Montserrat fonts do not have, with the built-in Montserrat of the same size as fallback for
# every other character. Source: Montserrat-Medium.ttf shipped in the lvgl component (SIL Open Font License 1.1),
# the same font the built-in LVGL fonts come from.
#
# Needs Node.js (npx) and the managed components (run "idf.py reconfigure" once).
set -eu
cd "$(dirname "$0")/../.."
TTF=managed_components/lvgl__lvgl/examples/xml_project/fonts/Montserrat-Medium.ttf
for size in 16 20 28; do
    out="main/fonts/cf_font_${size}.c"
    npx -y lv_font_conv@1.5.3 --font "$TTF" -r 0xB7,0x2026,0x2192 --size "$size" --bpp 4 --format lvgl \
        --no-compress --no-prefilter --lv-include lvgl.h --lv-font-name "cf_font_${size}" \
        --lv-fallback "lv_font_montserrat_${size}" -o "$out"
    # Labels take their line height from the primary font: use the metrics of the built-in font of that size,
    # not the box of these three glyphs.
    builtin="managed_components/lvgl__lvgl/src/font/lv_font_montserrat_${size}.c"
    line_height=$(sed -n 's/.*\.line_height = \([0-9]*\),.*/\1/p' "$builtin")
    base_line=$(sed -n 's/.*\.base_line = \([0-9]*\),.*/\1/p' "$builtin")
    sed -e "s/\.line_height = [0-9]*,/.line_height = ${line_height},/" \
        -e "s/\.base_line = [0-9]*,/.base_line = ${base_line},/" "$out" > "$out.tmp"
    mv "$out.tmp" "$out"
done
