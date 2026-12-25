#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-view, Zenith's picture viewer, and the picture decoders (DESIGN D70 stage 10, docs/d70-zenith.md 26), in FS-UAE
# through the cage rig: an A1200 (68EC020) with 8 MB of fast RAM, its image given Zenith as its package does
# (tools/zenith-install.sh: the viewer and /lib/img/*), pictures made by tools/mkzvtest.py (a rendered landscape and
# the test scene; IFF HAM6 and GIF from tools/mkpics.py). ztgallery -s starts the session and drives the viewer by keys;
# the pretend card's pixels are compared with what the same decoders give on the PC (tools/img-host-test.c):
#  - a PNG smaller than the window: shown pixel for pixel, centred
#  - a 1600 x 1200 JPEG fitted: decoded at 1/2 and reduced by the decoder to the shown size, exactly those pixels
#  - 100 %: larger than the server's room for one picture: the part on view decoded at full size (the detail), exact
#    (in the 640 x 256 run: the 640 x 480 one leaves an 8 MB machine too little room for the detail)
#  - turned a quarter right, fitted: the sharper decode afterwards, exactly the reduced picture turned
#  - next and previous through the folder: a progressive JPEG, an IFF HAM6, a BMP, a GIF, a PNG with alpha
#  - the program's start, each picture's decode time and its memory in the server (said; an emulator's figures)
#  - screenshots at true size in Daylight, Heritage and Undercity, the info panel, and at 640 x 256 (ZT_SHOTS)
#  - D73 (a third run at 640 x 256: the room for a detail on 8 MB): small text and thin lines fitted: decoded at the
#    shown size, within 40 dB of the exact area average; a PNG of the screen's own size (a screenshot) opened at 100 %
#    from its top left, every pixel on view its own (the detail)
# usage: tools/zview-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zv-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zv.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-files.zx" "$B/zenith-view.zx" "$B/img-jpeg.zx" "$B/img-png.zx" "$B/img-bmp.zx" \
    "$B/img-ilbm.zx" "$B/img-gif.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
cc -O2 -fwrapv -fno-strict-aliasing -Iuser/miniz -Idisplay/img -o "$OUT/imghost" tools/img-host-test.c display/img/jpeg.c display/img/bmp.c \
    display/img/imgrows.c display/img/imgkind.c display/img/imgscale.c display/img/png.c user/zcrc.c display/img/pic.c \
    user/miniz/miniz_tinfl.c 2>"$OUT/cc.log" || { echo "FAIL the host decoder"; cat "$OUT/cc.log"; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
python3 tools/mkzvtest.py "$OUT/data" || { echo "FAIL mkzvtest.py"; exit 1; }
# the raw keys: Space 0x40, '1' 0x01, i 0x17, w 0x11, r 0x13, q 0x10, BS 0x41, the left Amiga key 0x66, arrows
# 0x4C-0x4F, Return 0x44; Amiga+Space, Left, Return: the Zenith menu's Log out (the session ends).
# The window: its frame at 10,40, 420 x 300 inside (Daylight's frame: the inside at 11,63 since D112 step 5)
if [ -n "$ZV_SCRIPT" ]; then cp "$ZV_SCRIPT" "$OUT/s1.txt"; else
cat >"$OUT/s1.txt" <<'EOS'
session
sleep 1500
run /bin/zenith-view -v -at 10 40 -size 420 300 /root/zv/1-small.png
sleep 1500
moveto 630 470
dump /root/zv/d1.raw
key 0x17
sleep 300
key 0x17
sleep 900
moveto 630 470
dump /root/zv/d1b.raw
key 0x40
sleep 8000
moveto 630 470
dump /root/zv/d2.raw
key 0x01
sleep 20000
moveto 630 470
dump /root/zv/d3.raw
key 0x11
sleep 300
key 0x13
sleep 12000
moveto 630 470
dump /root/zv/d4.raw
key 0x13
key 0x13
key 0x13
sleep 300
key 0x17
sleep 12000
moveto 630 470
dump /root/zv/d5.raw
key 0x40
sleep 5000
moveto 630 470
dump /root/zv/d6.raw
key 0x40
sleep 2000
moveto 630 470
dump /root/zv/d7.raw
key 0x40
sleep 2000
key 0x40
sleep 1500
key 0x40
sleep 2000
moveto 630 470
dump /root/zv/d8.raw
key 0x41
key 0x41
key 0x41
key 0x41
key 0x41
sleep 9000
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
sleep 900
moveto 630 470
dump /root/zv/d9.raw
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
sleep 900
moveto 630 470
dump /root/zv/d10.raw
key 0x10
sleep 300
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
quit
EOS
cat >"$OUT/s2.txt" <<'EOS'
session
sleep 1200
run /bin/zenith-view -v -at 0 34 -size 630 186 /root/zv/2-photo.jpg
sleep 4500
moveto 630 250
dump /root/zv/e1.raw
key 0x01
sleep 20000
moveto 630 250
dump /root/zv/e3.raw
key 0x11
sleep 4000
key 0x17
sleep 600
moveto 630 250
dump /root/zv/e2.raw
key 0x10
sleep 300
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
quit
EOS
cat >"$OUT/s3.txt" <<'EOS'
session
sleep 1500
run /bin/zenith-view -v -at 0 34 -size 630 186 /root/zv/t/8-text.png
sleep 4000
moveto 630 250
dump /root/zv/f1.raw
key 0x40
sleep 25000
moveto 630 250
dump /root/zv/f2.raw
key 0x10
sleep 300
key 0x40 0x66
sleep 300
key 0x4C
sleep 100
key 0x44
sleep 600
quit
EOS
fi
{
    echo "mkdir /root/zv"; echo "mkdir /root/zv/t"
    for f in "$OUT"/data/*; do [ -f "$f" ] && echo "write $f /root/zv/$(basename "$f")"; done
    for f in "$OUT"/data/t/*; do echo "write $f /root/zv/t/$(basename "$f")"; done
    for f in "$OUT"/s*.txt; do echo "write $f /root/zv/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    # root's settings (its home is /): photos averaged to the size shown on this 68020 too (the default there is a
    # JPEG's scaled decode stretched by the server), so the shown pixels are the decoder's
    echo "mkdir /.config"; echo "mkdir /.config/zenith-view"; echo "write $OUT/zv-settings /.config/zenith-view/settings"
} > "$OUT/debugfs.cmd"
printf 'slideshow 5\nsmooth yes\n' > "$OUT/zv-settings"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
W=640 H=480
cat >"$OUT/zv-script.txt" <<EOS
wait zenix:/# 150
sleep 2
send ztgallery -fb ${W}x${H}x4 -s /root/zv/s1.txt\r
wait zenith: leaving 4500
sleep 8
send sync; echo zv-a-\$((40+2))\r
wait zv-a-42 60
send ztgallery -fb 640x256x4 -s /root/zv/s2.txt\r
wait zenith: leaving 1200
sleep 8
send sync; echo zv-b-\$((40+2))\r
wait zv-b-42 60
send ztgallery -fb 640x256x4 -s /root/zv/s3.txt\r
wait zenith: leaving 1800
sleep 8
send sync; echo zv-d-\$((40+2))\r
wait zv-d-42 60
send cd /root/zv\r
send time /lib/img/jpeg -s 624 468 2-photo.jpg > /dev/null; echo zv-t0-\$((40+2))\r
wait zv-t0-42 900
send time /lib/img/jpeg -s 1600 1200 2-photo.jpg > /dev/null; echo zv-t1-\$((40+2))\r
wait zv-t1-42 900
send time /lib/img/jpeg -s 100 75 2-photo.jpg > /dev/null; echo zv-t2-\$((40+2))\r
wait zv-t2-42 900
send time /lib/img/png 1-small.png > /dev/null; echo zv-t3-\$((40+2))\r
wait zv-t3-42 900
send time /lib/img/jpeg 3-prog.jpg > /dev/null; echo zv-t4-\$((40+2))\r
wait zv-t4-42 900
send time /lib/img/ilbm 4-ham.iff > /dev/null; echo zv-t5-\$((40+2))\r
wait zv-t5-42 900
send time /lib/img/bmp 5-pal.bmp > /dev/null; echo zv-t6-\$((40+2))\r
wait zv-t6-42 900
send time /lib/img/gif 6-dots.gif > /dev/null; echo zv-t7-\$((40+2))\r
wait zv-t7-42 900
send echo zv-c-\$((40+2))\r
wait zv-c-42 900
shot end
EOS
# the A1200 the other Zenith tests use (cycle exact: its times are a 14 MHz 68020's; the A4000 machine of the
# emulator runs this code about 2.6 times slower, measured); its 8 MB hold a pretend card of 640 x 480 with room
# for the photo fitted, and at 100 % for the part on view besides (the detail)
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zv.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zv.fs-uae" "$OUT/zv-script.txt" "$OUT/zv" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zv-serial-all.txt; tr -d '\r' < "$OUT/zv.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in d1 d1b d2 d3 d4 d5 d6 d7 d8 d9 d10 e1 e2 e3 f1 f2; do
    debugfs -R "dump /root/zv/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in e*|f*) w=640 h=256;; *) w=$W h=$H;; esac
    python3 tools/ztmodel.py png "$OUT/$f.raw" $w $h 4 "$OUT/$f.png" >/dev/null 2>&1
done
L1=$OUT/zv-serial-1.txt; sed '/zv-a-42/q' "$LA" > "$L1"
L2=$OUT/zv-serial-2.txt; sed -n '/zv-a-42/,/zv-b-42/p' "$LA" > "$L2"
L3=$OUT/zv-serial-3.txt; sed -n '/zv-b-42/,/zv-d-42/p' "$LA" > "$L3"
grep -a 'zenith-view: \(window\|shown\|detail\|.* decoded\|.* stopped\|say\|.*JPEG\|.*PNG\|.*ILBM\|.*GIF\|.*BMP\)' "$LA" |
    sed 's/^/  /' | head -60
python3 tools/zview-check.py "$OUT" "$L1" "$L2" "$OUT/imghost" "$L3"
r=$?
[ $r = 0 ] || pass=0
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in d1:daylight-small d2:daylight-fit d3:daylight-100 d4:daylight-turned d5:daylight-info d6:daylight-progressive \
             d7:daylight-ham d8:daylight-alpha d9:heritage d10:undercity e1:640x256 e2:640x256-info e3:640x256-100 \
             f1:text-fitted f2:screenshot-100; do
        [ -s "$OUT/${f%%:*}.png" ] && cp "$OUT/${f%%:*}.png" "$ZT_SHOTS/zv-${f#*:}.png"
    done
fi
exit $((1 - pass))
