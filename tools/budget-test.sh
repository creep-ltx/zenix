#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Budget (DESIGN D127 6.2, docs/d127-office.md 18) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB of
# fast RAM, Zenith installed as its package gives it (tools/zenith-install.sh). Parts:
#   rtg    a pretend card of 800 x 600 at 32 bits, Daylight: a first start, a line and a budget typed, undone, saved; a
#          year's document: every view, a bank's file read, a category learnt, found, a transfer, a recurring item, the
#          month and the year as a sheet, an .xlsx and a PDF (read on the PC), CSV
#   small  the same card of 640 x 256: the views, the form
#   items  the 800 x 600 card: items put into a category by keys, a line typed as CATEGORY/ITEM, shown, hidden, a click on
#          the mark, the year, the categories; the saved document read on the PC
#   kept   (d127-office.md 22) a line typed, Budget killed, started again: what was not saved is offered, taken back, saved
#   chip   zdesk on the chipset, 4, 8 and 16 colours: the month's bars, the year, the form (photographs of the screen)
#   speed  (asked for only) 10000 transactions opened, the views and keys timed: with BGT_CONF another processor's figures
#   floor  (asked for only, with ZENIX_FSUAE_SET=fast_memory=4096: the least Zenix is made for) zdesk, 10000 transactions
# ztgallery -s drives the card's parts by keys and clicks; zenith-budget's -v lines, the saved files and the pictures are
# checked by tools/budget-check.py. The documents are made on the PC by tools/budget-host-test.c's program.
# usage: tools/budget-test.sh   [PART...]   (only those parts; ZENIX_SERIAL, ZENIX_OUT as the other tests; BGT_PART="rtg small" the same;
#        BGT_FONT="NAME SIZE" or builtin: the chip part in that font, not MicroKnight;
#        ZT_SHOTS=DIR keeps the pictures as budget-*.png; BGT_CONF another fsuae/ config, BGT_THEME another theme)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-bgt-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-budget.XXXXXX")}; mkdir -p "$OUT"
B=${BGT_BUILD:-$OUT/build}           # (BGT_BUILD: a build kept between runs)
[ -n "$ZT_KEEP$BGT_BUILD" ] || trap 'rm -rf "$B"' EXIT
PARTS=${*:-${BGT_PART:-rtg small items kept chip}}
[ -n "$BGT_BUILD" ] && rm -f "$B/zenix.hdf"
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-budget.zx" "$B/zenith-office-budget" "$B/zenith-office-pdf" "$B/zenith-office-files" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 200M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
cc -w -O1 -fno-strict-aliasing -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$OUT/budget" tools/budget-host-test.c display/office/{bgt,bgtcsv,bgtout}.c \
    display/lib/zdec.c display/lib/zdecfn.c display/office/{fxcomp,fxeval,fxfn,numfmt,book,recalc,bookio,filter,chart,iff,pdfw,print,zdoc,xlsx,ods}.c display/ztools/zdefl.c user/zcrc.c display/ttf/ttf.c ports/ahiru/upstream/core/zip.c || { echo "FAIL the host program"; exit 1; }
cc -w -O1 -fno-strict-aliasing -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$OUT/office" tools/office-host-test.c display/lib/zdec.c \
    display/lib/zdecfn.c display/office/{fxcomp,fxeval,fxfn,fxmore,fxfin,fxstat,fxeng,numfmt,book,recalc,bookio,series,filter,chart,iff,pdfw,print,chdraw,chedit,zdoc,xlsx,ods}.c display/ztools/zdefl.c user/zcrc.c display/ttf/ttf.c ports/ahiru/upstream/core/zip.c || { echo "FAIL the office host program"; exit 1; }
python3 tools/budget-check.py data "$OUT/budget" "$D" || { echo "FAIL the test documents"; exit 1; }
for p in rtg small items kept speed; do python3 tools/budget-check.py script $p > "$D/s-$p.txt" || exit 1; done
printf '#!/bin/sh\nkill -9 $(pgrep $1)\n' > "$D/kill9.sh"     # (kept: a program's end without a word)
{
    echo "mkdir /root/zb"
    for f in "$D"/*; do echo "write $f /root/zb/$(basename "$f")"; done
    echo "write $B/zenith-budget.zx /bin/zenith-budget"; echo "sif /bin/zenith-budget mode 0100755"
    echo "mkdir /usr/lib/zenith-office"; echo "write $B/zenith-office-pdf /usr/lib/zenith-office/pdf"; echo "write $B/zenith-office-files /usr/lib/zenith-office/files"
    echo "write $B/zenith-office-budget /usr/lib/zenith-office/budget"
    echo "write display/office/budget.app /usr/share/zenith/apps/budget.app"
    f=/usr/share/fonts/amiga     # as the desktop package has it: zdesk's font on the chipset when none is chosen
    echo "mkdir /usr/share/fonts"; echo "mkdir $f"; echo "mkdir $f/microknight7"
    echo "write display/fonts/microknight7.font $f/microknight7.font"; echo "write display/fonts/microknight7/7 $f/microknight7/7"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    for p in $PARTS; do
        case $p in
        rtg|small|items|kept|speed)
            wh=800x600; [ $p = small ] && wh=640x256
            echo "send mkdir -p /.config/zenith; echo theme ${BGT_THEME:-daylight} > /.config/zenith/settings\\r"
            echo "sleep 2"
            echo "send ztgallery -fb ${wh}x4 -s /root/zb/s-$p.txt\\r"
            echo "wait zenith: leaving|ztgallery: end 3000"
            echo "sleep 6" ;;
        chip|floor) python3 tools/budget-check.py script $p ;;
        esac
        echo "send sync; echo zb-$p-\$((40+2))\\r"
        echo "wait zb-$p-42 60"
    done
    echo "shot end"
} > "$OUT/zb-script.txt"
ZENIX_FSUAE_SET="${ZENIX_FSUAE_SET:-fast_memory=8192}" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "${BGT_CONF:-fsuae/a1200-020-fast.fs-uae}" \
    "$OUT/zb.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zb.fs-uae" "$OUT/zb-script.txt" "$OUT/zb" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zb-serial-all.txt; tr -d '\r' < "$OUT/zb.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
debugfs -R "ls -l /.cache/zenith-office/unsaved" "$B/zenix.hdf" > "$OUT/unsaved.txt" 2>&1
for dir in /root/zb /; do
    debugfs -R "ls -l $dir" "$B/zenix.hdf" 2>/dev/null | awk '{print $NF}' | grep '\.raw$\|\.zbudget$\|\.zsheet$\|\.csv$\|\.pdf$\|\.xlsx$\|\.ods$' | while read -r f; do
        debugfs -R "dump $dir/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1
        case $f in
        small*.raw) python3 tools/ztmodel.py png "$OUT/$f" 640 256 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
        *.raw) python3 tools/ztmodel.py png "$OUT/$f" 800 600 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
        esac
    done
done
# shellcheck disable=SC2086
python3 tools/budget-check.py check "$OUT" "$LA" $PARTS
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/budget-$(basename "$f")"; done
fi
exit $r
