#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-write (DESIGN D127 6.4, docs/d127-office.md 20-21) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB
# of fast RAM, Zenith installed as its package gives it (tools/zenith-install.sh). Parts:
#   rtg    a pretend card of 800 x 600 at 32 bits, Daylight: a letter typed, styled, undone, saved, made a PDF; a
#          document opened, changed with keys and the pointer, saved again
#   files  .docx and .odt opened, their question, saved for both; a picture, a table; the saved ones read on the PC
#   spell  the spelling: wrong words marked, a suggestion taken, a word added
#   small  the same card of 640 x 256: a document opened, moved about in
#   speed  (asked for only) 100 pages opened, keys timed: with WR_CONF another processor's figures
#   floor  (asked for only, with ZENIX_FSUAE_SET=fast_memory=4096) zdesk on 4 MB: a letter typed, 100 pages opened
#   chip   zdesk on the chipset, 4, 8 and 16 colours: a document opened, typed in (photographs of the screen)
# ztgallery -s drives the card's parts by keys and clicks; zenith-write's -v lines and the pictures are checked by
# tools/write-check.py. The documents are made on the PC by tools/write-host-test.c's program.
# usage: tools/write-test.sh [PART]   (ZENIX_SERIAL, ZENIX_OUT as the other tests; WR_PART="rtg small chip" only those;
#        ZT_SHOTS=DIR keeps the pictures as write-*.png; WR_CONF another fsuae/ config, WR_THEME another theme)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-wr-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-write.XXXXXX")}; mkdir -p "$OUT"
B=${WR_BUILD:-$OUT/build}           # (WR_BUILD: a build kept between runs)
[ -n "$ZT_KEEP$WR_BUILD" ] || trap 'rm -rf "$B"' EXIT
PARTS=${1:-${WR_PART:-rtg files spell small chip}}
[ -n "$WR_BUILD" ] && rm -f "$B/zenix.hdf"
PARTFILES="zenith-office-wpdf zenith-office-wfiles zenith-office-spell spell-sv_SE.zsd spell-en_US.zsd"
# shellcheck disable=SC2086
make -s -j${WR_JOBS:-4} BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-write.zx" $(for f in $PARTFILES; do echo "$B/$f"; done) >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 200M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
tools/write-host-build.sh "$OUT/write" -w -O1 || { echo "FAIL the host program"; exit 1; }
python3 tools/write-check.py data "$OUT/write" "$D" || { echo "FAIL the test documents"; exit 1; }
for p in rtg small files spell speed; do python3 tools/write-check.py script $p > "$D/s-$p.txt" || exit 1; done
{
    echo "mkdir /root/zw"
    for f in "$D"/*; do [ -f "$f" ] && echo "write $f /root/zw/$(basename "$f")"; done
    echo "rm /bin/zenith-write"; echo "write $B/zenith-write.zx /bin/zenith-write"; echo "sif /bin/zenith-write mode 0100755"
    echo "mkdir /usr/lib/zenith-office"; echo "write $B/zenith-office-wpdf /usr/lib/zenith-office/wpdf"; echo "write $B/zenith-office-wfiles /usr/lib/zenith-office/wfiles"
    echo "write $B/zenith-office-spell /usr/lib/zenith-office/spell"
    echo "mkdir /usr/share/zenith-spell"; echo "write $B/spell-sv_SE.zsd /usr/share/zenith-spell/sv.zsd"; echo "write $B/spell-en_US.zsd /usr/share/zenith-spell/en.zsd"
    echo "write display/office/write.app /usr/share/zenith/apps/write.app"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    for p in $PARTS; do
        case $p in
        rtg|small|files|spell|speed)
            wh=800x600; [ $p = small ] && wh=640x256
            echo "send mkdir -p /.config/zenith; echo theme ${WR_THEME:-daylight} > /.config/zenith/settings\\r"
            echo "sleep 2"
            echo "send ztgallery -fb ${wh}x4 -s /root/zw/s-$p.txt\\r"
            echo "wait zenith: leaving|ztgallery: end 3000"
            echo "sleep 6" ;;
        chip|floor) python3 tools/write-check.py script $p ;;
        esac
        echo "send sync; echo zw-$p-\$((40+2))\\r"
        echo "wait zw-$p-42 60"
    done
    echo "shot end"
} > "$OUT/zw-script.txt"
ZENIX_FSUAE_SET="${ZENIX_FSUAE_SET:-fast_memory=8192}" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "${WR_CONF:-fsuae/a1200-020-fast.fs-uae}" \
    "$OUT/zw.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zw.fs-uae" "$OUT/zw-script.txt" "$OUT/zw" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zw-serial-all.txt; tr -d '\r' < "$OUT/zw.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
debugfs -R "ls -l /root/zw" "$B/zenix.hdf" 2>/dev/null | awk '{print $NF}' | grep '\.raw$\|\.zwrite$\|\.txt$\|\.md$\|\.pdf$\|\.docx$\|\.odt$' | while read -r f; do
    debugfs -R "dump /root/zw/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in
    small*.raw) python3 tools/ztmodel.py png "$OUT/$f" 640 256 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
    *.raw) python3 tools/ztmodel.py png "$OUT/$f" 800 600 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
    esac
done
# shellcheck disable=SC2086
python3 tools/write-check.py check "$OUT" "$LA" $PARTS
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/write-$(basename "$f")"; done
fi
exit $r
