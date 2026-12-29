#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-files, Zenith's file manager (DESIGN D70 stage 9, docs/d70-zenith.md 25), in FS-UAE through the cage rig: an
# A1200 (68EC020) with 8 MB of fast RAM, its image given Zenith as its package does (tools/zenith-install.sh) and test
# folders made by tools/mkzftest.py (/root/zf: a, b, big). ztgallery -s (display/test/ztgallery.c) starts the session
# and drives it as a user would (keys, clicks, drags); the files on the disk afterwards are the proof of each action.
#  - two windows side by side; a file dragged from one into the other is copied (EV_DROP, DND_GET); one dropped on a
#    folder's icon goes into it; a terminal and the desktop as targets. (Shift or Alt held at a drop cannot be tested
#    here: the kernel's key injection lets modifiers go at the end of each call; Ctrl-X and Ctrl-V test the move)
#  - keys: the filter typed, F2 rename, Ctrl-K a new folder, Del to the trash (and its .trashinfo), Ctrl-C/Ctrl-V
#  - a folder of BIG entries read in steps: the window answers, its count and time said
#  - screenshots of the card at true size in the three themes (800 x 600) and at 640 x 256 (ZT_SHOTS)
#  - the layout's own checks (zenith-files -v): every cell inside the view, above the status line
# usage: tools/zfiles-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests; ZF_BIG entries, default 3000)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zf-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zf.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
BIG=${ZF_BIG:-3000}
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-files.zx" >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
python3 tools/mkzftest.py "$OUT/data" "$BIG" || { echo "FAIL mkzftest.py"; exit 1; }
# the scripts (ztgallery's commands; display/test/ztgallery.c): $ZF_SCRIPT replaces them (a quick look)
# the raw keys: Ctrl 0x63, Shift 0x60, the left Amiga key 0x66; Return 0x44, Esc 0x45, Del 0x46, F2 0x51; arrows
# 0x4C-0x4F. Daylight's frame (1, 23, D112 step 5): window a's inside at 11,63, b's at 408,63 (both 380 x 300; zenith-files -v
# says them and the test checks); a's cells (88 x 64, 4 a row) at 19 + 88 c, 98 + 64 r (D108): Docs, notes.txt, song.mod,
# sunset.png, then Tool (its Amiga icon; Tool.info not shown); after song.mod's move sunset.png is the third and Tool
# the fourth, once a has seen it (it looks when an event comes, every 2 s at most: the pointer over it first)
if [ -n "$ZF_SCRIPT" ]; then cp "$ZF_SCRIPT" "$OUT/s1.txt"; else
cat >"$OUT/s1.txt" <<'EOS'
session
run /bin/zenith-files -v -at 10 40 -size 380 300 /root/zf/a
sleep 900
run /bin/zenith-files -v -at 410 40 -size 380 300 /root/zf/b
sleep 600
moveto 790 590
dump /root/zf/d1.raw
drag 151 130 598 250
sleep 600
click 239 130
key 0x32 0x63
click 598 330
key 0x34 0x63
sleep 600
moveto 200 330
drag 239 130 63 130
sleep 600
click 598 330
key 0x36
key 0x18
sleep 100
key 0x45
sleep 100
key 0x51
sleep 300
key 0x16 0x63
key 0x13
key 0x12
key 0x36
key 0x20
key 0x37
key 0x12
key 0x22
key 0x39
key 0x14
key 0x32
key 0x14
key 0x44
sleep 400
key 0x27 0x63
sleep 300
key 0x44
sleep 400
key 0x4E 0x60
sleep 100
key 0x46
sleep 400
click 327 130
sleep 100
key 0x33 0x63
sleep 100
click 598 330
sleep 100
key 0x34 0x63
sleep 600
key 0x28 0x63
sleep 300
moveto 790 590
dump /root/zf/d2.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
key 0x4D
arm
key 0x44
await
sleep 400
moveto 790 590
dump /root/zf/d3.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
key 0x4D
key 0x4D
arm
key 0x44
await
sleep 400
moveto 790 590
dump /root/zf/d4.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
arm
key 0x44
await
sleep 300
run /bin/term -c 30 -p 420,400 -e /bin/sh -c "read x; echo $x > /root/zf/dropped"
sleep 600
drag 151 130 520 520
sleep 300
click 520 520
key 0x44
sleep 300
drag 151 130 740 560
sleep 900
run /bin/zenith-files -v -at 200 120 -size 380 300 /root/zf/big
sleep 1500
key 0x4E 0x60
sleep 100
key 0x02
key 0x09
key 0x09
key 0x09
sleep 300
moveto 790 590
dump /root/zf/d5.raw
key 0x11 0x63
sleep 200
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
quit
EOS
cat >"$OUT/s2.txt" <<'EOS'
session
run /bin/zenith-files -v -at 0 34 -size 630 186 /root/zf/a
sleep 900
moveto 630 250
dump /root/zf/e1.raw
key 0x28 0x63
sleep 300
moveto 630 250
dump /root/zf/e2.raw
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
quit
EOS
fi
# the test folders onto the image (root's: its home is /), Tool a program
{
    echo "mkdir /root/zf"
    (cd "$OUT/data" && find . -type d | sort | sed 's|^\./||' | grep -v '^\.$' | while read -r d; do echo "mkdir /root/zf/$d"; done)
    (cd "$OUT/data" && find . -type f | sort | sed 's|^\./||' | while read -r f; do echo "write $OUT/data/$f /root/zf/$f"; done)
    echo "sif /root/zf/a/Tool mode 0100755"
    for f in "$OUT"/s*.txt; do echo "write $f /root/zf/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
W=800 H=600
cat >"$OUT/zf-script.txt" <<EOS
wait zenix:/# 150
sleep 2
send ztgallery -fb ${W}x${H}x4 -s /root/zf/s1.txt\r
wait zenith: leaving 3000
sleep 8
send sync; echo zf-a-\$((40+2))\r
wait zf-a-42 60
send ztgallery -fb 640x256x4 -s /root/zf/s2.txt\r
wait zenith: leaving 1200
sleep 8
send sync; echo zf-b-\$((40+2))\r
wait zf-b-42 60
send kill \$(pgrep displayd); sleep 3; zdesk -v > /tmp/zd.log 2>&1 &\r
sleep 12
send zenith-files -v /root/zf/a > /tmp/zfc.log 2>&1 &\r
sleep 25
shot chip
send gcontest keys 63 28 a8 e3\r
sleep 8
shot chiplist
send cat /tmp/zfc.log; echo zf-c-\$((40+2))\r
wait zf-c-42 60
EOS
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zf.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=4800 timeout -k 20 4900 python3 tools/shot.py "$OUT/zf.fs-uae" "$OUT/zf-script.txt" "$OUT/zf" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zf-serial-all.txt; tr -d '\r' < "$OUT/zf.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in d1 d2 d3 d4 d5 e1 e2; do
    debugfs -R "dump /root/zf/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in e*) w=640 h=256;; *) w=$W h=$H;; esac
    python3 tools/ztmodel.py png "$OUT/$f.raw" $w $h 4 "$OUT/$f.png" >/dev/null 2>&1
done
L1=$OUT/zf-serial-1.txt; sed '/zf-a-42/q' "$LA" > "$L1"
L2=$OUT/zf-serial-2.txt; sed -n '/zf-a-42/,/zf-b-42/p' "$LA" > "$L2"
L3=$OUT/zf-serial-3.txt; sed -n '/zf-b-42/,$p' "$LA" > "$L3"
ls_of() { debugfs -R "ls -l $1" "$B/zenix.hdf" 2>/dev/null; }
. tools/zfiles-checks.sh
grep -a 'zenith-files: \(folder\|window\|drop\|op\|drag\)' "$LA" | sed 's/^/  /' | head -40
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in d1:daylight-icons d2:daylight-list d3:heritage d4:undercity d5:big-folder e1:640x256-list e2:640x256-icons; do
        [ -s "$OUT/${f%%:*}.png" ] && cp "$OUT/${f%%:*}.png" "$ZT_SHOTS/zf-${f#*:}.png"
    done
    for f in chip:list chiplist:icons; do [ -s "$OUT/zf-${f%%:*}.png" ] && cp "$OUT/zf-${f%%:*}.png" "$ZT_SHOTS/zf-chipset-${f#*:}.png"; done
fi
exit $((1 - pass))
