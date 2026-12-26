#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's small tools (DESIGN D71, docs/d71-zenith-tools.md 9) in FS-UAE through the cage rig: an A1200 (68EC020) with
# 8 MB of fast RAM, Zenith installed as its package gives it (tools/zenith-install.sh), a pretend card of 800 x 600 at
# 32 bits in Daylight, Heritage and Undercity, then 640 x 256. ztgallery -s starts the session and drives each tool
# by keys and clicks; the tools' verbose lines (-v) and the card's dumps are checked by tools/ztools-check.py.
# Batch 2 (D71 12): archive (a zip: a folder, extract, add; a tar.gz), connect (places added, a failing mount, one
# removed), pdf (a written PDF: find on page 2, zoom; pycairo's with embedded TrueType when there is pycairo).
# usage: tools/ztools-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests; ZX_PART="calc monitor ..." only those;
#        ZX_THEMES="daylight ..." only those themes; an argument daylight|heritage|undercity|small: that run alone; ZT_SHOTS=DIR keeps the screenshots as ztools-TOOL-THEME-*.png)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zx-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-ztools.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
TOOLS=${ZX_PART:-calc monitor shot software mdview help archive connect pdf look}
THEMES=${ZX_THEMES:-daylight heritage undercity}
# one run of the four as a job of its own (tools/check.sh SPLIT: 126 minutes in one job were 4 boots' work in a row)
case "$1" in "") ;; small) THEMES="";; *) THEMES="$1"; ZX_NOSMALL=1;; esac
progs=""
for t in $TOOLS; do progs="$progs $B/zenith-$t.zx"; done
case " $TOOLS " in *" mdview "*|*" help "*) progs="$progs $B/img-png.zx";; esac
case " $TOOLS " in *" pdf "*) progs="$progs $B/img-jpeg.zx";; esac
# shellcheck disable=SC2086
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-view.zx" $progs >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 320M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
# zenith-mdview's and zenith-help's documents: every kind of block, a table, a picture, links (tools/ztools-check.py)
python3 tools/ztools-check.py data "$D" || { echo "FAIL the test documents"; exit 1; }
cp display/ttf/go.ttf "$D/testfont.ttf"
# a screenshot as a user other than the desktop's (root's session here): refused by the server (DESIGN D72 5, D74 2)
printf '#!/bin/sh\n/bin/sudo -u user /bin/zenith-shot -s -o /tmp/u.png > /root/zx/grab-user.txt 2>&1\necho status $? >> /root/zx/grab-user.txt\nls /tmp/u.png >> /root/zx/grab-user.txt 2>&1\n' > "$D/r-grab-user.sh"
runs=""
for th in $THEMES; do
    # shellcheck disable=SC2086
    python3 tools/ztools-check.py script "$th" 800 600 $TOOLS > "$D/s-$th.txt" || exit 1
    runs="$runs $th:800:600"
done
if [ -z "$ZX_NOSMALL" ]; then
    # shellcheck disable=SC2086
    python3 tools/ztools-check.py script small 640 256 $TOOLS > "$D/s-small.txt" || exit 1
    runs="$runs small:640:256"
fi
{
    echo "mkdir /root/zx"
    for f in "$D"/*; do [ -d "$f" ] || echo "write $f /root/zx/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    n=0
    for r in $runs; do
        th=${r%%:*}; wh=${r#*:}; w=${wh%%:*}; h=${wh#*:}
        t=$th; [ "$th" = small ] && t=daylight
        echo "send mkdir -p /.config/zenith; echo theme $t > /.config/zenith/settings\\r"
        echo "sleep 2"
        echo "send ztgallery -fb ${w}x${h}x4 -s /root/zx/s-$th.txt\\r"
        echo "wait zenith: leaving 4500"
        echo "sleep 8"
        n=$((n + 1))
        echo "send sync; echo zx-$n-\$((40+2))\\r"
        echo "wait zx-$n-42 60"
    done
    echo "send ls -l /root/Pictures /Pictures 2>/dev/null; sync; echo zx-end-\$((40+2))\\r"
    echo "wait zx-end-42 60"
    echo "shot end"
} > "$OUT/zx-script.txt"
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zx.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=16000 timeout -k 20 16100 python3 tools/shot.py "$OUT/zx.fs-uae" "$OUT/zx-script.txt" "$OUT/zx" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zx-serial-all.txt; tr -d '\r' < "$OUT/zx.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
debugfs -R "ls -l /root/zx" "$B/zenix.hdf" 2>/dev/null | awk '{print $NF}' | grep '\.raw$' | while read -r f; do
    debugfs -R "dump /root/zx/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in *-small-*) w=640 h=256;; *) w=800 h=600;; esac
    python3 tools/ztmodel.py png "$OUT/$f" $w $h 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1
done
debugfs -R "dump /root/zx/grab-user.txt $OUT/grab-user.txt" "$B/zenix.hdf" >/dev/null 2>&1
# batch 2 (D71 12): the zip as the window left it, a file it extracted, the places file
debugfs -R "dump /root/zx/test.zip $OUT/test.zip" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /root/zx/test/docs/notes/todo.txt $OUT/extracted-todo.txt" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /.config/zenith-files/places $OUT/places" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "ls /Pictures" "$B/zenix.hdf" 2>/dev/null | tr -s ' ' '\n' | grep -o 'Screenshot.*' > "$OUT/pictures.txt" || true
debugfs -R "ls -p /Pictures" "$B/zenix.hdf" 2>/dev/null | awk -F/ '$6 ~ /^Screenshot/ {print $6}' | while IFS= read -r f; do
    debugfs -R "dump \"/Pictures/$f\" \"$OUT/$f\"" "$B/zenix.hdf" >/dev/null 2>&1
done
grep -a 'zenith-\(calc\|monitor\|shot\|software\|mdview\|help\|archive\|connect\|pdf\): \|grab: ' "$LA" | sed 's/^/  /' | head -250
# shellcheck disable=SC2086
python3 tools/ztools-check.py check "$OUT" "$LA" $TOOLS
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/ztools-$(basename "$f")"; done
fi
exit $r
