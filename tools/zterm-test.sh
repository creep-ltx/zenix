#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-term, Zenith's terminal (DESIGN D70 stage 11, docs/d70-zenith.md 27), in FS-UAE through the cage rig: an
# A1200 (68EC020) with 8 MB of fast RAM, Zenith installed as its package gives it (tools/zenith-install.sh), the text
# art of tools/mkansi.py. ztgallery -s starts the session and drives the terminal by keys and the mouse; the pretend
# card's pixels are compared with the cells the art was made of (tools/zterm-check.py):
#  - a board's 80 x 25 screen as telnet's PC mode sends it in a window (OSC 7730: the rules and the VGA's colours):
#    every cell's pixels (blocks and halves filled exactly, shades the mix of their two colours, box lines through the
#    cell's middle, letters in their colours), the rows of blocks touching; in Go Mono 14 (smooth, Daylight), in the
#    Amiga's 8 x 8 Topaz (Heritage's own font) and in Undercity
#  - a second tab (the right Amiga key and T): the tab bar, the art redrawn under it; back to the first tab
#  - a shell session: the theme's colours; a line selected with the mouse, copied (the session's clipboard, DPY_CLIP)
#    and pasted back into a program, which writes it to a file: the same text
#  - 2,000 lines through cat: its time in zenith-term (Go Mono 14, the 8 x 8) and in term (an emulator's figures);
#    the scrollback paged back (the title says how far) and to the end again
#  - a shell in each theme's own font (Go Mono 14; Heritage's Topaz 8): the screenshots
#  - 640 x 256: the art's first 21 rows and 76 columns (art-small) in the 8 x 8 on the smallest screen; an Amiga
#    board's Latin-1 bytes with the 8-bit rule (telnet's Amiga mode), each byte a cell in the ROM's Topaz
# Screenshots at true size (ZT_SHOTS): zt-THEME-art.png, zt-THEME-shell.png, zt-tabs.png, zt-640x256.png.
# usage: tools/zterm-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
#        ZT_PART=speed tools/zterm-test.sh   only the 2,000 lines' times and the server's counts (no checks; with
#        UDIAG=-DZT_PROFILE in the environment, the server's profile)
cd "$(dirname "$0")/.." || exit 1
export ZENITH_THEMES="daylight heritage undercity"     # (these only: their places in the menu stay)
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zt-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zterm.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-term.zx" "$B/term.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
python3 tools/mkansi.py "$OUT/data" || { echo "FAIL mkansi.py"; exit 1; }
D=$OUT/data
printf '#!/bin/sh\ncat /root/zt/art.ans\nsleep 100000\n' > "$D/art.sh"
printf '#!/bin/sh\ncat /root/zt/art-small.ans\nsleep 100000\n' > "$D/art-small.sh"
printf '#!/bin/sh\ncat /root/zt/amiga.ans\nsleep 100000\n' > "$D/amiga.sh"
printf '#!/bin/sh\n/bin/zenith-term -v -p 100,120 -c 40 -r 6 -f topaz 8 -e /bin/sh /root/zt/amiga.sh\n' > "$D/r-amiga.sh"
printf '#!/bin/sh\ncat /root/zt/shell.txt\ncat > /root/zt/pasted.txt\nsh\n' > "$D/shell.sh"
printf '#!/bin/sh\ncat /root/zt/shell.txt\nsh\n' > "$D/shell2.sh"
printf '#!/bin/sh\n/bin/zenith-term -v -p 8,40 -c 80 -r 24 -e /bin/sh /root/zt/shell2.sh\n' > "$D/r-shell2.sh"
cat > "$D/speed.sh" <<'EOS'
#!/bin/sh
sh -c 'time cat /root/zt/lines.txt' 2> /root/zt/time-$1.txt
echo done-$1
sleep 100000
EOS
# every program the session starts, through a script (ztgallery's run takes 8 words)
printf '#!/bin/sh\n/bin/zenith-term -v -p 8,40 -e /bin/sh /root/zt/art.sh\n' > "$D/r-art.sh"
printf '#!/bin/sh\n/bin/zenith-term -v -p 8,40 -c 80 -r 24 -f topaz 8 -e /bin/sh /root/zt/shell.sh\n' > "$D/r-shell.sh"
printf '#!/bin/sh\n/bin/zenith-term -v -p 8,40 -c 80 -r 25 -f go-mono 14 -e /bin/sh /root/zt/speed.sh smooth\n' > "$D/r-smooth.sh"
printf '#!/bin/sh\n/bin/zenith-term -v -p 8,40 -c 80 -r 25 -f topaz 8 -e /bin/sh /root/zt/speed.sh topaz\n' > "$D/r-topaz.sh"
printf '#!/bin/sh\n/bin/term -c 80 -r 25 -e /bin/sh /root/zt/speed.sh term\n' > "$D/r-term.sh"
printf '#!/bin/sh\n/bin/zenith-term -v -p 0,30 -f topaz 8 -e /bin/sh /root/zt/art-small.sh\n' > "$D/r-640.sh"
# the raw keys: the right Amiga key 0x67 held, Shift 0x60, Ctrl 0x63, the left Amiga key 0x66; t 0x14, c 0x33,
# v 0x34, d 0x22, 1 0x01, Up 0x4C, Down 0x4D, Right 0x4E, Return 0x44, Space 0x40
# The Zenith menu's Theme sub-menu by the keyboard (as zsession-test): Amiga+Space, Down x3, Right, Down x N, Return
theme() {   # N: 0 daylight, 1 heritage, 2 undercity
    printf 'key 0x40 0x66\nsleep 200\nkey 0x4D\nkey 0x4D\nkey 0x4D\nsleep 100\nkey 0x4E\n'
    for _ in $(seq "$1"); do printf 'key 0x4D\n'; done
    printf 'arm\nkey 0x44\nawait\nsleep 2500\nmoveto 790 590\n'
}
logout() { printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'; }
{
    printf 'session\nsleep 1500\nrun /bin/sh /root/zt/r-art.sh\nsleep 4000\n'
    printf 'moveto 790 590\ndump /root/zt/a-day.raw\n'
    printf 'key 0x14 0x67\nsleep 3000\nmoveto 790 590\ndump /root/zt/a-tab2.raw\n'
    printf 'key 0x01 0x67\nsleep 2500\nmoveto 790 590\ndump /root/zt/a-tab1.raw\n'
    theme 1; printf 'dump /root/zt/a-her.raw\n'
    theme 2; printf 'dump /root/zt/a-und.raw\n'
    theme 0
    logout
} > "$D/s1.txt"
{   # the shell, in the 8 x 8 (known cells: the mouse's places below); Daylight's frame puts the inside at 9,63 (D112 step 5's title bar)
    printf 'session\nsleep 1500\nrun /bin/sh /root/zt/r-shell.sh\n'
    printf 'sleep 4000\nmoveto 790 590\ndump /root/zt/s-day.raw\n'
    printf 'drag 12 67 258 67\nsleep 300\nkey 0x33 0x67\nsleep 200\nkey 0x34 0x67\nsleep 600\nkey 0x44\nsleep 200\n'
    printf 'key 0x22 0x63\nsleep 1500\n'
    theme 1; printf 'dump /root/zt/s-her.raw\n'
    theme 2; printf 'dump /root/zt/s-und.raw\n'
    theme 0
    logout
} > "$D/s2.txt"
{   # the speed: 2,000 lines through cat in each terminal, one after another; then the scrollback
    printf 'session\nsleep 1500\n'
    printf 'run /bin/sh /root/zt/r-smooth.sh\nsleep 30000\n'
    printf 'moveto 790 590\ndump /root/zt/v-before.raw\nkey 0x4C 0x60\nsleep 600\nmoveto 790 590\ndump /root/zt/v-1.raw\n'
    printf 'key 0x4C 0x67\nsleep 800\nkey 0x4C 0x67\nsleep 800\nmoveto 790 590\ndump /root/zt/v-back.raw\n'
    printf 'key 0x4D 0x67\nsleep 600\nkey 0x4D 0x67\nsleep 600\nkey 0x4D 0x60\nsleep 600\n'
    printf 'moveto 400 300\nwheel -3\nsleep 400\nwheel 2\nsleep 400\nwheel 2\nsleep 400\nmoveto 790 590\ndump /root/zt/v-live.raw\n'    # (D135)
    printf 'run /bin/sh /root/zt/r-topaz.sh\nsleep 30000\n'
    printf 'run /bin/sh /root/zt/r-term.sh\nsleep 30000\n'
    logout
} > "$D/s3.txt"
{   # ZT_PART=speed: only the 2,000 lines in each font, with the server's counts (and, built with UDIAG=-DZT_PROFILE,
    # its profile on serial) around each
    printf 'session\nsleep 1500\nstat start\n'
    printf 'run /bin/sh /root/zt/r-smooth.sh\nsleep 30000\nstat smooth\n'
    printf 'run /bin/sh /root/zt/r-topaz.sh\nsleep 30000\nstat topaz\n'
    logout
} > "$D/s6.txt"
{   # a shell in each theme's own font (Go Mono 14, Heritage's Topaz 8): the screenshots
    printf 'session\nsleep 1500\nrun /bin/sh /root/zt/r-shell2.sh\nsleep 4000\nmoveto 790 590\ndump /root/zt/t-day.raw\n'
    # the font a size larger and back (RA+=, RA+-), the 80 x 32 and 80 x 25 presets (RA+H, RA+G)
    printf 'key 0x0C 0x67\nsleep 3000\nkey 0x0B 0x67\nsleep 1500\nkey 0x25 0x67\nsleep 1500\nkey 0x24 0x67\nsleep 1500\n'
    theme 1; printf 'dump /root/zt/t-her.raw\n'
    theme 2; printf 'dump /root/zt/t-und.raw\n'
    theme 0
    logout
} > "$D/s5.txt"
{   # 640 x 256: the art in the 8 x 8
    printf 'session\nsleep 1500\nrun /bin/sh /root/zt/r-640.sh\nsleep 4000\n'
    printf 'moveto 630 250\ndump /root/zt/a-640.raw\n'
    printf 'run /bin/sh /root/zt/r-amiga.sh\nsleep 3000\nmoveto 630 250\ndump /root/zt/a-amiga.raw\n'
    logout
} > "$D/s4.txt"
{
    echo "mkdir /root/zt"
    for f in "$D"/*; do echo "write $f /root/zt/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
if [ "$ZT_PART" = speed ]; then cat >"$OUT/zt-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send ztgallery -fb 800x600x4 -s /root/zt/s6.txt\r
wait zenith: leaving 4500
sleep 8
send sync; cat /root/zt/time-*.txt; echo zt-d-$((40+2))\r
wait zt-d-42 60
shot end
EOS
else cat >"$OUT/zt-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send ztgallery -fb 800x600x4 -s /root/zt/s1.txt\r
wait zenith: leaving 4500
sleep 8
send sync; echo zt-a-$((40+2))\r
wait zt-a-42 60
send ztgallery -fb 800x600x4 -s /root/zt/s2.txt\r
wait zenith: leaving 4500
sleep 8
send sync; echo zt-b-$((40+2))\r
wait zt-b-42 60
send ztgallery -fb 800x600x4 -s /root/zt/s3.txt\r
wait zenith: leaving 4500
sleep 8
send sync; echo zt-c-$((40+2))\r
wait zt-c-42 60
send ztgallery -fb 800x600x4 -s /root/zt/s5.txt\r
wait zenith: leaving 4500
sleep 8
send sync; echo zt-e-$((40+2))\r
wait zt-e-42 60
send ztgallery -fb 640x256x4 -s /root/zt/s4.txt\r
wait zenith: leaving 4500
sleep 8
send sync; cat /root/zt/time-*.txt; cat /root/zt/pasted.txt; echo; echo zt-d-$((40+2))\r
wait zt-d-42 60
shot end
EOS
fi
# (24 MB: with less than 14 MB free the session leaves the theme's art out of the wallpaper, desk.c desk_art, and the model draws it)
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zt.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zt.fs-uae" "$OUT/zt-script.txt" "$OUT/zt" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zt-serial-all.txt; tr -d '\r' < "$OUT/zt.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in a-day a-tab2 a-tab1 a-her a-und s-day s-her s-und t-day t-her t-und v-before v-1 v-back v-live a-640 a-amiga; do
    debugfs -R "dump /root/zt/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in a-640|a-amiga) w=640 h=256;; *) w=800 h=600;; esac
    python3 tools/ztmodel.py png "$OUT/$f.raw" $w $h 4 "$OUT/$f.png" >/dev/null 2>&1
done
debugfs -R "dump /root/zt/pasted.txt $OUT/pasted.txt" "$B/zenix.hdf" >/dev/null 2>&1
for t in smooth topaz term; do debugfs -R "dump /root/zt/time-$t.txt $OUT/time-$t.txt" "$B/zenix.hdf" >/dev/null 2>&1; done
grep -a 'zenith-term: \|ztgallery: dump' "$LA" | sed 's/^/  /' | head -80
if [ "$ZT_PART" = speed ]; then
    grep -a 'real\|displayd: prof\|ztgallery: bench' "$LA" | sed 's/^/  /'
    exit 0
fi
python3 tools/zterm-check.py "$OUT" "$LA" display/zt/themes
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in a-day:daylight-art a-her:heritage-art a-und:undercity-art t-day:daylight-shell t-her:heritage-shell \
             t-und:undercity-shell s-day:daylight-topaz s-und:undercity-topaz a-tab2:tabs v-back:scrollback \
             a-640:640x256 a-amiga:amiga-board; do
        [ -s "$OUT/${f%%:*}.png" ] && cp "$OUT/${f%%:*}.png" "$ZT_SHOTS/zt-${f#*:}.png"
    done
fi
exit $r
