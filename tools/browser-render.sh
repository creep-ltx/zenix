#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web's rendering against Firefox (DESIGN D94, docs/d94-render.md): every page of tools/tests/browser/render/
# laid out by NetSurf's core as Zenix builds it (the PC's headless front ends, tools/host/browser-host.c, without and
# with JavaScript, measuring text with Zenix's own Go fonts and font sizes: ZFONTS) and by headless Firefox
# (tools/browser-render-ff.cjs, the same Go fonts); each element's box compared, the drawings painted side by side.
#   tools/browser-render.sh [OUT] [PAGE...]
# Environment: NODE_PATH must reach puppeteer-core (not part of Zenix); FIREFOX (default /usr/bin/firefox); WIDTH (800);
# SCALE (the page's scale in percent, as zweb.c sets it from the desktop: 150 on a 1.5x desktop); HOST_DIR (the two
# front ends already built: tools/browser-host-test.sh with HOST_OUT; else built here). The front ends run in the C
# locale, as Zenix reads numbers (D113: a Swedish locale read an SVG path's "8.81" as 8 and drew no icon). Firefox runs headless with a
# profile of its own in OUT. Prints a table (per page: the share of elements whose boxes match, whose sizes match, and
# of the picture's 8 x 8 tiles that match); OUT/report.txt has every element, OUT/NAME.side.png Firefox | Zenix.
cd "$(dirname "$0")/.." || exit 1
OUT=${1:-${TMPDIR:-/tmp}/zenix-render}; shift
mkdir -p "$OUT/pages" "$OUT/profile"
OUT=$(cd "$OUT" && pwd)
W=${WIDTH:-800}
HW=$((W * ${SCALE:-100} / 100))         # (the host's window in drawn pixels: its CSS width is W at any scale)
if [ -z "$HOST_DIR" ]; then
    HOST_DIR=$OUT/host
    HOST_OUT=$HOST_DIR bash tools/browser-host-test.sh > "$OUT/build.log" 2>&1 ||
        { echo "FAIL building the front ends: $(grep -m3 FAIL "$OUT/build.log")"; exit 1; }
fi
cp tools/tests/browser/render/*.html "$OUT/pages/"
python3 -c 'from PIL import Image
Image.new("RGB",(48,48),(250,250,40)).save("'"$OUT"'/pages/pic.gif")
Image.new("RGB",(320,120),(60,140,220)).save("'"$OUT"'/pages/wide.gif")'
if [ $# = 0 ]; then set -- "$OUT"/pages/*.html; else set -- "${@/#/$OUT/pages/}"; set -- "${@/%/.html}"; fi
R=ports/netsurf/upstream/netsurf/resources
for pg in "$@"; do
    n=$(basename "$pg" .html)
    for k in zw zj; do
        b=browser-host; [ $k = zj ] && b=browser-host-js
        env LC_ALL=C ASAN_OPTIONS=detect_leaks=0 HOME="$OUT" ZFONTS="$PWD/display/ttf" BOXES=1 CLIPS=1 ${ZSLIM_ON:-ZSLIM_OFF=1} BMPPIX=1 \
            ${SCALE:+SCALE=$SCALE} timeout 120 "$HOST_DIR/$b" "$PWD/$R" "file://$pg" "$HW" > "$OUT/$n.$k.txt" 2> "$OUT/$n.$k.err" ||
            echo "FAIL $n in $b: $(tail -2 "$OUT/$n.$k.err")"
    done
done
FF=$(command -v "${FIREFOX:-/usr/bin/firefox}")
if [ -z "$FF" ] || ! node -e 'require("puppeteer-core")' 2>/dev/null; then
    echo "SKIP Firefox (no firefox, or no puppeteer-core on NODE_PATH)"
    exit 0
fi
timeout 600 node tools/browser-render-ff.cjs "$OUT" "$W" "$PWD/display/ttf" "$OUT/profile" "$@" > "$OUT/ff.log" 2>&1 ||
    { echo "FAIL Firefox: $(tail -3 "$OUT/ff.log")"; exit 1; }
python3 tools/browser-render.py "$OUT" "$PWD/display/ttf" "${SCALE:-100}"
