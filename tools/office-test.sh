#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Office (DESIGN D127, docs/d127-office.md 10) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB of
# fast RAM, Zenith installed as its package gives it (tools/zenith-install.sh). Parts:
#   rtg    a pretend card of 800 x 600 at 32 bits, Daylight: zenith-sheet typed in, computed, undone, saved, a CSV read
#   files  .xlsx and .ods: one with what Sheet does not keep, saved over after its question, saved for LibreOffice, a zip
#          bomb, 10000 cells timed; the saved ones read on the PC, by LibreOffice too
#   filter  a filter by the keys and the pointer: values, a condition, taken off, undone; rows hidden; copied, saved
#   chart  a chart made, changed by its cells, moved and sized by the keys and the pointer, its kind changed, printed, saved
#   small  the same card of 640 x 256: a document opened, moved about in
#   kept   (d127-office.md 22) a cell typed, Sheet killed, started again: what was not saved is offered, taken back, saved
#   speed  (asked for only) 1000 formulas computed, keys timed: with OFF_CONF another processor's figures
#   floor  (asked for only, with ZENIX_FSUAE_SET=fast_memory=4096: the least Zenix is made for) zdesk, 10000 cells of an
#          .xlsx changed and saved, a document too large
#   chip   zdesk on the chipset, 4, 8 and 16 colours: the document opened, a cell typed (photographs of the screen)
# ztgallery -s drives the first two by keys and clicks; zenith-sheet's -v lines and the pictures are checked by
# tools/office-check.py. The documents are made on the PC by tools/office-host-test.c's program.
# usage: tools/office-test.sh [PART...]   (ZENIX_SERIAL, ZENIX_OUT as the other tests; OFF_PART="rtg files filter chart small chip" only those;
#        ZT_SHOTS=DIR keeps the pictures as office-*.png; OFF_CONF another fsuae/ config, OFF_THEME another
#        theme for the card's parts)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-off-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-office.XXXXXX")}; mkdir -p "$OUT"
B=${OFF_BUILD:-$OUT/build}           # (OFF_BUILD: a build kept between runs)
[ -n "$ZT_KEEP$OFF_BUILD" ] || trap 'rm -rf "$B"' EXIT
PARTS=${*:-${OFF_PART:-rtg files filter chart kept small chip}}
[ -n "$OFF_BUILD" ] && rm -f "$B/zenix.hdf"
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-sheet.zx" "$B/zenith-office-pdf" "$B/zenith-office-files" "$B/zenith-office-filt" "$B/zenith-office-chart" "$B/zenith-office-functions" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 200M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
cc -w -O1 -fno-strict-aliasing -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$OUT/office" tools/office-host-test.c display/lib/zdec.c \
    display/lib/zdecfn.c display/office/{fxcomp,fxeval,fxfn,fxmore,fxfin,fxstat,fxeng,numfmt,book,recalc,bookio,series,filter,chart,iff,pdfw,print,chdraw,chedit,zdoc,xlsx,ods}.c display/ztools/zdefl.c user/zcrc.c display/ttf/ttf.c ports/ahiru/upstream/core/zip.c || { echo "FAIL the host program"; exit 1; }
python3 tools/office-check.py data "$OUT/office" "$D" || { echo "FAIL the test documents"; exit 1; }
for p in rtg small files filter chart kept speed; do python3 tools/office-check.py script $p > "$D/s-$p.txt" || exit 1; done
printf '#!/bin/sh\nkill -9 $(pgrep $1)\n' > "$D/kill9.sh"     # (kept: a program's end without a word)
{
    echo "mkdir /root/zo"
    for f in "$D"/*; do echo "write $f /root/zo/$(basename "$f")"; done
    echo "rm /bin/zenith-sheet"; echo "write $B/zenith-sheet.zx /bin/zenith-sheet"; echo "sif /bin/zenith-sheet mode 0100755"
    echo "mkdir /usr/lib/zenith-office"; echo "write $B/zenith-office-pdf /usr/lib/zenith-office/pdf"; echo "write $B/zenith-office-files /usr/lib/zenith-office/files"
    echo "write $B/zenith-office-filt /usr/lib/zenith-office/filter"; echo "write $B/zenith-office-chart /usr/lib/zenith-office/chart"
    echo "write $B/zenith-office-functions /usr/lib/zenith-office/functions"
    echo "write display/office/sheet.app /usr/share/zenith/apps/sheet.app"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    for p in $PARTS; do
        case $p in
        rtg|small|files|filter|chart|kept|speed)
            wh=800x600; [ $p = small ] && wh=640x256
            echo "send mkdir -p /.config/zenith; echo theme ${OFF_THEME:-daylight} > /.config/zenith/settings\\r"
            echo "sleep 2"
            echo "send ztgallery -fb ${wh}x4 -s /root/zo/s-$p.txt\\r"
            echo "wait zenith: leaving|ztgallery: end 3000"
            echo "sleep 6" ;;
        chip|floor) python3 tools/office-check.py script $p ;;
        esac
        echo "send sync; echo zo-$p-\$((40+2))\\r"
        echo "wait zo-$p-42 60"
    done
    echo "shot end"
} > "$OUT/zo-script.txt"
ZENIX_FSUAE_SET="${ZENIX_FSUAE_SET:-fast_memory=8192}" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "${OFF_CONF:-fsuae/a1200-020-fast.fs-uae}" \
    "$OUT/zo.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zo.fs-uae" "$OUT/zo-script.txt" "$OUT/zo" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zo-serial-all.txt; tr -d '\r' < "$OUT/zo.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
debugfs -R "cat /.config/zenith-sheet/recent" "$B/zenix.hdf" > "$OUT/recent.txt" 2>/dev/null
debugfs -R "ls -l /.cache/zenith-office/unsaved" "$B/zenix.hdf" > "$OUT/unsaved.txt" 2>&1
debugfs -R "ls -l /root/zo" "$B/zenix.hdf" 2>/dev/null | awk '{print $NF}' | grep '\.raw$\|\.zsheet$\|\.csv$\|\.pdf$\|\.xlsx$\|\.ods$' | while read -r f; do
    debugfs -R "dump /root/zo/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in
    small*.raw) python3 tools/ztmodel.py png "$OUT/$f" 640 256 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
    *.raw) python3 tools/ztmodel.py png "$OUT/$f" 800 600 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
    esac
done
# shellcheck disable=SC2086
python3 tools/office-check.py check "$OUT" "$LA" $PARTS
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/office-$(basename "$f")"; done
fi
exit $r
