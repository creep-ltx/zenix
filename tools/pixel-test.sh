#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-pixel, the icon and font editor (DESIGN D134, docs/d134-pixel.md) in FS-UAE through the cage rig: an A1200
# (68EC020) with 8 MB of fast RAM, Zenith installed as its package gives it (tools/zenith-install.sh). Parts:
#   rtg    a pretend card of 800 x 600 at 32 bits, Daylight: a picture drawn in with keys and the mouse, undone, saved under
#          a name; MicroKnight's A and B changed, saved, saved under another name; a font begun; a file that is no picture
#   small  the same card of 640 x 256: a picture, a font
#   kept   a picture changed, the editor killed, started again: what was not saved is offered, taken back, saved
#   chip   zdesk on the chipset, 8 and 16 colours: a picture and a font (photographs of the screen)
# The saved files are read on the PC and compared point by point (tools/pixel-check.py).
# usage: tools/pixel-test.sh   [PART...]   (ZENIX_SERIAL, ZENIX_OUT as the other tests; PIX_BUILD: a build kept between runs;
#        ZT_SHOTS=DIR keeps the pictures as pixel-*.png)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-pix-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-pixel.XXXXXX")}; mkdir -p "$OUT"
B=${PIX_BUILD:-$OUT/build}
[ -n "$ZT_KEEP$PIX_BUILD" ] || trap 'rm -rf "$B"' EXIT
PARTS=${*:-rtg small kept chip}
[ -n "$PIX_BUILD" ] && rm -f "$B/zenix.hdf"
tools/seed-make.sh -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-pixel.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 120M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/pixel-check.py data "$D" || { echo "FAIL the test pictures"; exit 1; }
for p in rtg small kept; do python3 tools/pixel-check.py script $p > "$D/s-$p.txt" || exit 1; done
printf '#!/bin/sh\nkill -9 $(pgrep $1)\n' > "$D/kill9.sh"
{
    echo "mkdir /root/zp"
    for f in "$D"/*; do echo "write $f /root/zp/$(basename "$f")"; done
    echo "write $B/zenith-pixel.zx /bin/zenith-pixel"; echo "sif /bin/zenith-pixel mode 0100755"
    echo "write display/ztools/pixel.app /usr/share/zenith/apps/pixel.app"
    echo "mkdir /usr/share/fonts"
    for f in /usr/share/fonts/amiga /root/zp; do      # (zdesk's font; the one that is changed here)
        [ $f = /root/zp ] || echo "mkdir $f"
        echo "mkdir $f/microknight7"
        echo "write display/fonts/microknight7.font $f/microknight7.font"; echo "write display/fonts/microknight7/7 $f/microknight7/7"
    done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    for p in $PARTS; do
        case $p in
        rtg|small|kept)
            wh=800x600; [ $p = small ] && wh=640x256
            echo "send mkdir -p /.config/zenith; echo theme daylight > /.config/zenith/settings\\r"
            echo "sleep 2"
            echo "send ztgallery -fb ${wh}x4 -s /root/zp/s-$p.txt\\r"
            echo "wait zenith: leaving|ztgallery: end 3000"
            echo "sleep 6" ;;
        chip) python3 tools/pixel-check.py script $p ;;
        *) echo "pixel-test: no part $p" >&2; exit 2 ;;
        esac
        echo "send sync; echo zp-$p-\$((40+2))\\r"
        echo "wait zp-$p-42 60"
    done
    echo "shot end"
} > "$OUT/zp-script.txt"
ZENIX_FSUAE_SET="${ZENIX_FSUAE_SET:-fast_memory=8192}" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zp.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zp.fs-uae" "$OUT/zp-script.txt" "$OUT/zp" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zp-serial-all.txt; tr -d '\r' < "$OUT/zp.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
debugfs -R "ls -l /.cache/zenith-office/unsaved" "$B/zenix.hdf" > "$OUT/unsaved.txt" 2>&1
for f in made.png kept.png mine.font tiny.font microknight7.font mine/7 tiny/9 microknight7/7 {rtg-{start,drawn,saved,font,new},small-{picture,font},kept-{asked,back}}.raw; do
    d=/root/zp; case $f in tiny*) d=;; esac         # (a new one's folder is the home folder)
    debugfs -R "dump $d/$f $OUT/${f/\//.}" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in
    small*.raw) python3 tools/ztmodel.py png "$OUT/$f" 640 256 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
    *.raw) python3 tools/ztmodel.py png "$OUT/$f" 800 600 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
    esac
done
# shellcheck disable=SC2086
python3 tools/pixel-check.py check "$OUT" "$LA" $PARTS
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/{rtg,small,kept,zp}-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/pixel-$(basename "$f")"; done
fi
exit $r
