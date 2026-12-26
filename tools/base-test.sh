#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-base (DESIGN D127 19, docs/d127-office.md) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB of fast
# RAM, Zenith installed as its package gives it (tools/zenith-install.sh). Parts:
#   rtg    a pretend card of 800 x 600 at 32 bits, Daylight: a database begun from the collection's template, records
#          typed (a link by its name's beginning, a choice, yes and no by the space bar), sorted, a query built from the
#          cells, totals, one record as a form, undo, find, a field added, written as CSV, for Sheet, Excel and
#          LibreOffice and as PDF; opened again; a CSV read into a new table
#   big    100,000 records made on the PC: opened, the last row shown, sorted by a field that has its index, a record changed
#   small  the same card of 640 x 256: the database opened, the form, a query
#   chip   zdesk on the chipset, 4, 8 and 16 colours: a database opened, a record typed, the form (photographs of the screen)
#   speed  (asked for only, BASE_LIMIT=12000) the big database: an index made, find, a query, totals, each key timed; BASE_CONF another
#          processor's figures
#   floor  (asked for only, with ZENIX_FSUAE_SET=fast_memory=4096: the least Zenix is made for) zdesk and the big database
# ztgallery -s drives the card's parts by keys and clicks; zenith-base's -v lines, the files it wrote and the pictures are
# checked by tools/base-check.py. The databases are made on the PC by tools/base-host-test.c's program.
# usage: tools/base-test.sh [PART]   (ZENIX_SERIAL, ZENIX_OUT as the other tests; BASE_PART="rtg big small chip" only those;
#        ZT_SHOTS=DIR keeps the pictures as base-*.png; BASE_CONF another fsuae/ config, BASE_THEME another theme)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-base-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-base.XXXXXX")}; mkdir -p "$OUT"
B=${BASE_BUILD:-$OUT/build}           # (BASE_BUILD: a build kept between runs)
[ -n "$ZT_KEEP$BASE_BUILD" ] || trap 'rm -rf "$B"' EXIT
PARTS=${1:-${BASE_PART:-rtg big small chip}}
[ -n "$BASE_BUILD" ] && rm -f "$B/zenix.hdf"
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-base.zx" "$B/zenith-office-sheets" "$B/zenith-office-pdf" "$B/zenith-office-files" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 200M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
cc -w -O1 -fno-strict-aliasing -Itools/host/ztools -Iuser -Idisplay/office -o "$OUT/base" tools/base-host-test.c display/lib/zdec.c || { echo "FAIL the host program"; exit 1; }
# shellcheck disable=SC2086
python3 tools/base-check.py data "$OUT/base" "$D" $PARTS || { echo "FAIL the test databases"; exit 1; }
for p in rtg big small speed; do python3 tools/base-check.py script $p > "$D/s-$p.txt" || exit 1; done
{
    echo "mkdir /root/zb"
    for f in "$D"/*; do echo "write $f /root/zb/$(basename "$f")"; done
    echo "rm /bin/zenith-base"; echo "write $B/zenith-base.zx /bin/zenith-base"; echo "sif /bin/zenith-base mode 0100755"
    echo "mkdir /usr/lib/zenith-office"; echo "write $B/zenith-office-pdf /usr/lib/zenith-office/pdf"; echo "write $B/zenith-office-files /usr/lib/zenith-office/files"
    echo "write $B/zenith-office-sheets /usr/lib/zenith-office/sheets"
    echo "write display/office/base.app /usr/share/zenith/apps/base.app"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    for p in $PARTS; do
        case $p in
        rtg|small|big|speed)
            wh=800x600; [ $p = small ] && wh=640x256
            echo "send mkdir -p /.config/zenith; echo theme ${BASE_THEME:-daylight} > /.config/zenith/settings\\r"
            echo "sleep 2"
            echo "send ztgallery -fb ${wh}x4 -s /root/zb/s-$p.txt\\r"
            echo "wait zenith: leaving|ztgallery: end $([ $p = speed ] && echo 9000 || echo 3000)"
            echo "sleep 6" ;;
        chip|floor) python3 tools/base-check.py script $p || { echo "FAIL the script $p" >&2; exit 1; } ;;
        esac
        echo "send sync; echo zb-$p-\$((40+2))\\r"
        echo "wait zb-$p-42 60"
    done
    echo "shot end"
} > "$OUT/zb-script.txt"
ZENIX_FSUAE_SET="${ZENIX_FSUAE_SET:-fast_memory=8192}" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "${BASE_CONF:-fsuae/a1200-020-fast.fs-uae}" \
    "$OUT/zb.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=${BASE_LIMIT:-7000} timeout -k 20 $((${BASE_LIMIT:-7000} + 100)) python3 tools/shot.py "$OUT/zb.fs-uae" "$OUT/zb-script.txt" "$OUT/zb" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zb-serial-all.txt; tr -d '\r' < "$OUT/zb.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for dir in /root/zb ""; do
    debugfs -R "ls -l ${dir:-/}" "$B/zenix.hdf" 2>/dev/null | awk '{print $NF}' | grep '\.raw$\|\.zbase$\|\.zbase-[jl]$\|\.csv$\|\.pdf$\|\.xlsx$\|\.ods$\|\.zsheet$' | while read -r f; do
        [ "$f" = big.zbase ] && continue
        debugfs -R "dump $dir/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1
        case $f in
        small*.raw) python3 tools/ztmodel.py png "$OUT/$f" 640 256 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
        *.raw) python3 tools/ztmodel.py png "$OUT/$f" 800 600 4 "$OUT/${f%.raw}.png" >/dev/null 2>&1 ;;
        esac
    done
done
# shellcheck disable=SC2086
python3 tools/base-check.py check "$OUT" "$LA" $PARTS
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/base-$(basename "$f")"; done
fi
exit $r
