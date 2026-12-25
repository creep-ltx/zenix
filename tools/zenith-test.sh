#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's display server (DESIGN D70 stages 2-3, docs/d70-zenith.md 20) in FS-UAE through the cage rig: an A1200
# (68EC020) with 8 MB of fast RAM, its image given /sbin/displayd-zenith and the drop-in /etc/svctab.d/zenith as the
# package zenith gives them (tools/zenith-install.sh). zenproof (display/test/zenproof.c) makes a pretend card
# (dpytest -fb's way) and draws tools/zenscene.py's scene on it as the desktop's window: gradients, translucent fills,
# rounded rectangles, PNG pictures with alpha (display/img/png.c: RGBA, a palette with tRNS, grey + alpha) at two
# opacities, smooth text in Go Regular at 12, 14, 20, 24 and 32 lines on plain colours and over pictures; then it
# times text (sharp and smooth) and dumps the card. Checked:
#  - init applied the drop-in; the service display started /sbin/displayd-zenith (not /sbin/displayd)
#  - DPY_CAPS: RGB, alpha and smooth fonts at 32 and 16 bits; the fonts loaded smooth (ttf2font -a ran once a size)
#  - every pixel of the card (800 x 600 A8R8G8B8, then R5G6B5) is tools/zenscene.py's model's, which is
#    written from deep.h's formulas and reads the pictures with PIL and the fonts' ZAF1 files from the disk
#  - the base displayd has none of the Zenith code (its symbols); displayd-zenith's size said
# The card's pictures are kept as true-size PNGs: OUT/zenith-800x600-32.png, OUT/zenith-800x600-16.png (and copied
# to ZENITH_SHOTS when it is set).
# usage: tools/zenith-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zenith-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zenith.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZENITH_KEEP" ] || trap 'rm -rf "$B"' EXIT      # (ZENITH_KEEP=1: the build and its image kept)
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/zenproof.zx" \
    "$B/displayd.uelf" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
NM=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}nm
n=$("$NM" "$B/displayd.uelf" | grep -cE ' (deep_put|deep_pens|bm_rfill|bm_rimage|bm_cov|font_tload|font_rrun|dp_[a-z]+|img_argb)$')
check "the base displayd has none of Zenith's code (displayd-zenith: $(stat -c %s "$B/displayd-zenith.zx") bytes, displayd: $(stat -c %s "$B/displayd.zx"))" "$([ "$n" = 0 ] && echo 0 || echo 1)"

tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
# room for the dumps (2.9 MB) beside the themes: the test's own copy of the image grown to 48 MB
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 48M >/dev/null 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
P=$OUT/pics
python3 tools/zenscene.py pics "$P" || { echo "FAIL the pictures"; exit 1; }
python3 tools/zenscene.py scene 800 600 /root/zp "$OUT/scene32.txt" && echo "dump /root/zp/s32.raw" >>"$OUT/scene32.txt"
python3 tools/zenscene.py scene 800 600 /root/zp "$OUT/scene16.txt" && echo "dump /root/zp/s16.raw" >>"$OUT/scene16.txt"
printf 'caps\nbench 20\n' >"$OUT/bench.txt"      # the same timings on the base displayd (svctest reg: its pens)
{
    echo "mkdir /root/zp"
    for f in "$P"/*.png "$OUT/scene32.txt" "$OUT/scene16.txt" "$OUT/bench.txt"; do echo "write $f /root/zp/$(basename "$f")"; done
    echo "rm /bin/zenproof"; echo "write $B/zenproof.zx /bin/zenproof"; echo "sif /bin/zenproof mode 0100755"
} | debugfs -w -f - "$B/zenix.hdf" >/dev/null 2>&1

cat >"$OUT/zt-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send zenproof -fb 800x600x4 /root/zp/scene32.txt\r
wait zenproof: end 900
sleep 4
send zenproof -fb 800x600x2 /root/zp/scene16.txt\r
wait zenproof: end 900
sleep 4
send svctest reg display -5 /sbin/displayd; zenproof -fb 800x600x4 /root/zp/bench.txt\r
wait zenproof: end 900
sleep 4
send sync; echo zt-end-$((40+2))\r
wait zt-end-42 60
shot end
EOS
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zt.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=1400 timeout -k 20 1500 python3 tools/shot.py "$OUT/zt.fs-uae" "$OUT/zt-script.txt" "$OUT/zt" \
    >"$OUT/shot.log" 2>&1
L=$OUT/zt-serial.txt; tr -d '\r' < "$OUT/zt.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"

grep -aq '^init: /etc/svctab.d/zenith: display: /sbin/displayd-zenith$' "$L"
check "init applied the drop-in /etc/svctab.d/zenith" $?
[ "$(grep -ac 'svc: display: started /sbin/displayd-zenith ' "$L")" = 2 ] && [ "$(grep -ac 'svc: display: started /sbin/displayd ' "$L")" = 1 ]
check "the service display started /sbin/displayd-zenith twice, /sbin/displayd only after svctest registered it again" $?
grep -aq 'zenproof: caps 0 flags 255 bits 32 800x600 scale 2 fonts 32' "$L"
check "32 bits: DPY_CAPS says RGB, alpha, smooth fonts, shared images, pixels, turned and fractional text, 32-bit pixels (D113), the card's bits and size, the font table" $?
grep -aq 'zenproof: caps 0 flags 255 bits 16 800x600 scale 2 fonts 32' "$L"
check "16 bits (R5G6B5): the same" $?
[ "$(grep -acE 'zenproof: font [1-5] go (12|14|20|24|32) smooth -> [0-9]+, [0-9]+ lines, baseline [0-9]+, flags (4|5)$' "$L")" -ge 10 ]
check "the five smooth sizes loaded in both runs (DPYFF_SMOOTH)" $?
[ "$(grep -acE 'displayd: /usr/share/fonts/truetype/go.ttf drawn smooth at (12|14|20|24|32) lines' "$L")" -eq 5 ]
check "ttf2font -a drew each size once (the second run read the cache)" $?
[ "$(grep -acE 'zenproof: png [0-4] /root/zp/[a-z-]+.png [0-9]+x[0-9]+ type [0-9] depth 8 -> [1-9][0-9]*$' "$L")" -ge 10 ]
check "the five PNG pictures decoded and uploaded as IMG_ARGB in both runs" $?
grep -aq 'zenproof: png 1 /root/zp/folder.png 24x24 type 3 ' "$L" && grep -aq 'zenproof: png 2 /root/zp/shadow-a.png [0-9x]* type 4 ' "$L"
check "... among them a palette picture with tRNS and a grey + alpha one" $?
mkdir -p "$OUT/fonts/go"
for f in s32.raw s16.raw; do debugfs -R "dump /root/zp/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1; done
for s in 12 14 20 24 32; do debugfs -R "dump /var/cache/fonts/go/$s.aa $OUT/fonts/go/$s.aa" "$B/zenix.hdf" >/dev/null 2>&1; done
ptr() { grep -a "zenproof: pointer 0 " "$L" | sed -n "$1p" | awk '{ print $4 - $7, $5 - $8 }'; }
r=$(python3 tools/zenscene.py check "$OUT/scene32.txt" "$P" "$OUT/fonts" "$OUT/s32.raw" 800 600 4 $(ptr 1) \
    --png "$OUT/zenith-800x600-32.png"); echo "$r" | sed 's/^\(PASS\|FAIL\) /\1 32 bits: /'
case "$r" in PASS*) ;; *) pass=0;; esac
r=$(python3 tools/zenscene.py check "$OUT/scene16.txt" "$P" "$OUT/fonts" "$OUT/s16.raw" 800 600 2 $(ptr 2) \
    --png "$OUT/zenith-800x600-16.png"); echo "$r" | sed 's/^\(PASS\|FAIL\) /\1 16 bits: /'
case "$r" in PASS*) ;; *) pass=0;; esac
grep -a 'zenproof: bench ' "$L" | sed 's/^.*zenproof: /  /'
[ "$(grep -ac 'zenproof: bench .* us a glyph (an emulator' "$L")" -ge 10 ]
check "the text timings ran (sharp and smooth, both Zenith runs, and the base displayd's sharp ones; an emulator's figures)" $?
[ "$(grep -acE 'zenproof: frac [1-9][0-9]* of 95 nonzero \(0\)' "$L")" -ge 2 ]
check "DPY_FONT_FRAC: the smooth go 14's advances carry fractions (ZAFF_FRAC, D107) in both runs" $?
[ "$(grep -acE 'zenproof: bench smooth go 14 (in 1/64 pixel|turned 30 degrees)' "$L")" -ge 4 ]
check "TA_FRAC and TA_TURN runs drawn and timed in both Zenith runs (an emulator's figures)" $?
grep -aqE 'zenproof: caps -[0-9]+ flags 0 bits 0' "$L"
check "the base displayd refuses DPY_CAPS (re-registered by svctest for the last run): no RGB, the classic look" $?
if [ -n "$ZENITH_SHOTS" ]; then mkdir -p "$ZENITH_SHOTS" && cp "$OUT"/zenith-*.png "$ZENITH_SHOTS/"; fi
exit $((1 - pass))
