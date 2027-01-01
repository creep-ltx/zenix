#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DESIGN D65 (docs/d65-native-rtg.md 16): the text consoles and the desktop on a graphics card with Zenix's own driver,
# in FS-UAE through the cage rig: an A1200 (68EC020, 4 MB of fast RAM) with an emulated Picasso II+ (Cirrus GD5428,
# 2 MB, `graphics_card = picasso-ii+`), booted the normal way (no zenixboot, no AmigaOS screen, no Picasso96):
#  card:  the driver loaded at boot (init, gfxcard); the consoles on the card at 800 x 600 (100 x 37 at D66's auto
#         8 x 16 cells, the terminal's size) with the boot log, screenprefs' card rows; Amiga+F2 (console 2's login on
#         the card) and back; the consoles at 640 x 480 (80 x 30), and a size left unanswered going back after 10 s; the desktop on the card
#         (displayd's line, DPY_CARD, a screenshot), Amiga+F2 from it to the consoles' picture and back; the desktop
#         at 1024 x 768 live, one unanswered going back; the display server killed while shown: the consoles back;
#         console-card off: the chipset's console (the monitor switch passes the Amiga's picture); no D43 record
#  panic: a STACK_TEST build's `crash idle`: the panic screen on the card (white on dark red)
#  mmu:   the same machine with a 68030 and full memory protection: the desktop drawn on the card (its pages granted)
#  glass, glass030: DESIGN D139 13: a program's own screen while the desktop is on the card: the Amiga's picture through the
#         monitor switch, the consoles and the desktop on the card between, another desktop size, the server killed
#  scale: DESIGN D66 (docs/d66-ui-scaling.md 9): at 1024 x 768 the consoles' cells (auto 8 x 16: 128 x 48; 16 x 32 and
#         8 x 8 live; one unanswered going back; CARD_GEOM through screenprefs --list), the desktop's scale (1x, 2x:
#         512 x 384 with every card pixel of a window's inside its pen, 1.5x, auto, a scale too big refused, screenprefs'
#         command and its keep test), saved and applied at the next boot (gfxcard's cell, displayd's scale); screenshots
#  zenith: DESIGN D70 stage 7 (docs/d70-zenith.md 23): an A1200 with a 68020 (no MMU: the test reads the card's memory),
#         4 MB of fast RAM and 16 MB on Zorro III (FS-UAE's), Zenith installed as its package does: the session (ztgallery -s) on the card at 800 x 600 x 16
#         (displayd-zenith's own choice: the deepest the card has), Daylight and Undercity, then at 8 bits (the deep
#         screen dithered into the fixed palette) as /etc/screen says; the card's memory dumped and compared with
#         tools/zsmodel.py's model (16 bits: R5G6B5PC; 8 bits: every pixel's index); FS-UAE's screenshots kept
#         ZENITH_CPU=68040-NOMMU: the same on a 68040 (dp_fill's MOVE16)
#  login: D65 12.1: the graphical login on the card with `zdesk-card off` in /etc/screen: guest's Desktop session on the
#         chipset (the display server started anew for it), Log out: the login screen on the card again; then with
#         `desktop-card off`: the login screen on the chipset, guest's Zenith session on the card all the same
# usage: tools/card-test.sh [card] [panic] [mmu] [glass] [glass030] [scale] [zenith] [login]     (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENITH_THEMES="daylight heritage undercity"     # (these only: their places in the menu stay)
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-card-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-card.XXXXXX")}; mkdir -p "$OUT"
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
CARD="graphics_card=picasso-ii+;graphics_card_memory=2048;window_width=800;window_height=600;zoom=auto"

build() {       # build DIR [make variables]
    rm -rf "$1"
    tools/seed-make.sh -s BUILD="$1" $2 "$1/zenix.adf" "$1/zenix.hdf" >"$1.log" 2>&1 ||
        { echo "FAIL build $1:"; grep -v 'RWX permissions' "$1.log" | tail -15; exit 1; }
}
emu() {         # emu NAME BUILD [extra fsuae settings]: the script $OUT/NAME-script.txt, the serial log cleaned
    local n=$1
    ZENIX_FSUAE_SET="$CARD${3:+;$3}" ZENIX_BUILD="$2" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
        "$OUT/$n.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=500 timeout -k 20 800 python3 tools/shot.py "$OUT/$n.fs-uae" "$OUT/$n-script.txt" "$OUT/$n" \
        >/dev/null 2>&1
    tr -d '\r' < "$OUT/$n.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$OUT/$n-serial.txt"
}
# the colour of the screenshot's picture at (fx, fy) of its inner part (the emulator's black frame left out)
pix() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB'); w, h = im.size
bb = im.point(lambda v: 255 if v > 8 else 0).getbbox() or (0, 0, w, h)
x = bb[0] + int((bb[2] - bb[0]) * $2); y = bb[1] + int((bb[3] - bb[1]) * $3)
print('%02X%02X%02X' % im.getpixel((x, y)))"; }
near() { python3 -c "
g = bytes.fromhex('$1'); w = [int(c, 16) * 17 for c in '$2']
exit(0 if all(abs(a - b) <= 40 for a, b in zip(g, w)) else 1)"; }
# how much of the screenshot's picture is lit (the console's text: a fraction of bright pixels)
lit() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('L'); d = im.getdata()
print(sum(1 for v in d if v > 100))"; }

card_run() {
    local n=card L B=$OUT/build
    build "$B" "DIWV=0x38"
    cat >"$OUT/$n-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send dmesg | grep -E '^(card|gfxcard)'; termtest size; screenprefs -l | grep -E '^(console|desktop)-card '; echo a-end\r
wait a-end 30
sleep 2
shot cons
send gcontest keys 66 51 d1 e6; sleep 5; gcontest keys 66 50 d0 e6; echo k-end\r
sleep 3
shot con2
wait k-end 30
sleep 2
send screenprefs -y console-card 640x480; echo rc=$?; termtest size; echo b-end\r
wait b-end 30
sleep 2
shot cons640
send screenprefs console-card 1024x768; echo rc=$?; termtest size; echo c-end\r
wait c-end 40
send screenprefs -y console-card 800x600; echo rc=$?; termtest size; echo d-end\r
wait d-end 30
send : > /tmp/c1; dpytest -f /tmp/c1 > /tmp/d1.log 2>&1 &\r
sleep 10
send printf 'win A 300 120 4\nwin B 200 100 9\ncard\n' >> /tmp/c1\r
sleep 6
shot desk
send gcontest keys 66 51 d1 e6; sleep 5; gcontest keys 66 50 d0 e6; echo e-end\r
sleep 3
shot deskcon
wait e-end 30
sleep 3
shot desk2
send screenprefs -y desktop-card 1024x768x8; echo rc=$?; printf 'card\n' >> /tmp/c1; echo f-end\r
wait f-end 30
sleep 3
shot desk1024
send screenprefs desktop-card 640x480x8; echo rc=$?; printf 'card\n' >> /tmp/c1; echo g-end\r
wait g-end 40
sleep 3
send screenprefs -y desktop-card 800x600x16; echo rc=$?; printf 'card\n' >> /tmp/c1; echo g2-end\r
wait g2-end 30
sleep 3
shot desk16
send kill -9 $(pgrep displayd); sleep 3; echo h-end\r
wait h-end 30
sleep 2
shot killed
send cat /tmp/d1.log; dmesg | grep -E 'displayd|given back|RTG'; echo i-end\r
wait i-end 30
send screenprefs -y console-card off; echo rc=$?; termtest size; echo card-end-$((40+2))\r
wait card-end-42 30
sleep 3
shot chip
EOS
    emu $n "$B"
    L=$OUT/$n-serial.txt
    grep -a -q '^card: Picasso II+, GD5428, 2048 KB at 0x600000, registers at 0xe90000' "$L" &&
        grep -a -q '^card: driver picasso2 loaded' "$L" && grep -a -q '^card: the consoles at 800x600, 100x37 (8x16 cells)' "$L"
    check "card: the Picasso II+ found and its driver loaded at boot; the consoles at 800 x 600, 100 x 37 (D66's auto: 8 x 16 cells)" $?
    sed -n '/^a-end/q;p' "$L" | grep -a -q 'termtest size: rows 37 columns 100'
    check "card: the terminal's size is the card's: 37 rows of 100 columns" $?
    grep -a -q '^console-card 800x600 100x37 [*]$' "$L" && grep -a -q '^console-card 1024x768 128x48$' "$L" &&
        grep -a -q '^desktop-card 800x600x8 (next start) [*]$' "$L" && grep -a -q '^desktop-card 1024x768x8 (next start)$' "$L"
    check "card: screenprefs --list: the consoles' sizes (800 x 600 in effect), the desktop's (800 x 600, its default)" $?
    for s in cons con2 cons640 desk deskcon desk2 desk1024 desk16 killed chip; do
        [ -f "$OUT/$n-$s.png" ] || { echo "FAIL card: no screenshot $s"; pass=0; }
    done
    a=$(lit "$OUT/$n-cons.png"); b=$(lit "$OUT/$n-con2.png")
    [ "$a" -gt 4000 ] && [ "$b" -gt 100 ] && [ "$b" -lt "$a" ]
    check "card: the boot log on the card (lit $a), console 2's login prompt after Amiga+F2 (lit $b)" $?
    sed -n '/console-card 640x480; echo/,/^b-end/p' "$L" | grep -a -q 'termtest size: rows 30 columns 80'
    check "card: the consoles at 640 x 480 live: 80 x 30" $?
    sed -n '/console-card 1024x768; echo/,/^c-end/p' "$L" | grep -a -q 'not kept: back to the mode before' &&
        sed -n '/console-card 1024x768; echo/,/^c-end/p' "$L" | grep -a -q 'termtest size: rows 30 columns 80'
    check "card: a consoles' size left unanswered goes back by itself after 10 s" $?
    grep -a -q "displayd: the card's desktop 800x600, 8 bits, at 0x700000, 800 bytes a row" "$L" &&
        grep -a -q '^dpytest: open 0 screen 800x600 depth 4' "$L" &&
        grep -a -q '^dpytest: card 0 800x600x8 flags 5 out 0x0 screen 800x600' "$L"
    check "card: the desktop on the card (800 x 600, 8 bits, the card's second half), DPY_CARD live and a driver's" $?
    c1=$(pix "$OUT/$n-desk.png" 0.75 0.75); c2=$(pix "$OUT/$n-deskcon.png" 0.75 0.75); c3=$(pix "$OUT/$n-desk2.png" 0.75 0.75)
    near "$c1" 344 && ! near "$c2" 344 && near "$c3" 344
    check "card: the desktop's colour on the card ($c1), the consoles' picture after Amiga+F2 ($c2), the desktop again ($c3)" $?
    grep -a -q '^dpytest: card 0 1024x768x8 flags 5 out 0x0 screen 1024x768' "$L" &&
        sed -n '/desktop-card 640x480x8; echo/,/^g-end/p' "$L" | grep -a -q 'not kept: back to the mode before'
    check "card: the desktop at 1024 x 768 live; 640 x 480 left unanswered goes back to 1024 x 768" $?
    c16=$(pix "$OUT/$n-desk16.png" 0.75 0.75)
    grep -a -q '^desktop-card 800x600x16 (next start)$' "$L" && ! grep -a -q '^desktop-card 1024x768x16' "$L" &&
        grep -a -q "displayd: the card's desktop 800x600, 16 bits, at 0x700000, 1600 bytes a row" "$L" &&
        grep -a -q '^dpytest: card 0 800x600x16 flags 5 out 0x0 screen 800x600' "$L" && near "$c16" 344
    check "card: D70 stage 7: 16 bits where they fit (800 x 600 listed, 1024 x 768 not); the desktop at 800 x 600 x 16 live, its colour ($c16)" $?
    k=$(pix "$OUT/$n-killed.png" 0.75 0.75)
    grep -a -q 'display: console 1 given back by pid' "$L" && ! near "$k" 344
    check "card: the display server killed while shown: the consoles' picture back at once ($k)" $?
    ! grep -a -q 'displayd: RTG screen' "$L"
    check "card: no D43 record and no AmigaOS screen in play" $?
    sed -n '/console-card off; echo/,/^card-end-42/p' "$L" | grep -a -q 'termtest size: rows 32 columns 80' &&
        grep -a -q '^card: the consoles back on the chipset' "$L"
    check "card: console-card off: the chipset's console (80 x 32), the monitor switch to the Amiga" $?
}

# DESIGN D139 13: a program's own screen (the chipset's) while the desktop is on the card: the monitor switch to the
# Amiga's picture as long as it is in front. glass (a 68020) and glass030 (memory protection: the checked grab)
glass_run() {   # glass_run NAME CPU
    local n=$1 B=$OUT/build L
    [ -f "$B/zenix.hdf" ] || build "$B" "DIWV=0x38"
    # (with memory protection dpytest may not read the card's picture)
    { cat <<'EOS'; [ "$2" = 68020 ] && printf 'send d ptrcount\\r\nwait dpytest: ptrcount [0-9] 30\n'; cat <<'EOT'; } >"$OUT/$n-script.txt"
wait zenix:/# 180
send : > /tmp/c1; dpytest -f /tmp/c1 2>&1 &\r
wait dpytest: open 60
send d() { echo "$*" >> /tmp/c1; }; d win A 300 120 4; d scr 320 256 4 0 0; d scr 320 256 4 576 0\r
wait dpytest: scr [0-9] 60
send sleep 3; echo s1-$((40+2))\r
wait s1-42 30
shot screen
send gcontest keys 66 51 d1 e6; sleep 90; gcontest keys 66 50 d0 e6; sleep 3; echo s3-$((40+2))\r
wait zenix login: 60
sleep 2
shot console
wait s3-42 150
shot again
send for i in 1 2 3 4 5 6 7 8; do d mouse 120 120; done; sleep 3; echo m1-$((40+2))\r
wait m1-42 30
send gcontest keys 66 36 b6 e6; sleep 3; echo s4-$((40+2))\r
wait s4-42 30
shot desk
EOS
send gcontest keys 66 36 b6 e6; sleep 3; echo s5-$((40+2))\r
wait s5-42 30
shot front
send screenprefs -y desktop-card 640x480x8; sleep 3; echo s6-$((40+2))\r
wait s6-42 40
shot size
send d scrfront 1; sleep 2; d scrclose; sleep 3; echo s7-$((40+2))\r
wait s7-42 40
shot closed
send zintro -q -v > /tmp/i.log 2>&1 & sleep 8; echo i1-$((40+2))\r
wait i1-42 60
shot intro
send gcontest keys 45 c5; sleep 4; cat /tmp/i.log; echo i2-$((40+2))\r
wait i2-42 60
send d scr 320 256 4 512 0\r
wait dpytest: scr [1-9] 60
send sleep 2; kill -9 $(pgrep displayd); sleep 3; dmesg | grep -E '^mmu|refused'; echo s8-$((40+2))\r
wait s8-42 40
shot killed
EOT
    emu $n "$B" "cpu=$2;fast_memory=4096"
    L=$OUT/$n-serial.txt
    for s in screen console again desk front size closed intro killed; do
        [ -f "$OUT/$n-$s.png" ] || { echo "FAIL $n: no screenshot $s"; pass=0; return; }
    done
    # the picture's first block (pen 0: 0x059) and its eighth (pen 7: 0x124); the desktop's pen 0 is 0x344
    pic() { near "$(pix "$OUT/$n-$1.png" 0.06 0.06)" 059 && near "$(pix "$OUT/$n-$1.png" 0.94 0.06)" 124; }
    dsk() { near "$(pix "$OUT/$n-$1.png" 0.75 0.75)" 344; }
    grep -a -q 'dpytest: scr -19' "$L" && grep -a -q 'dpytest: scr [1-9]' "$L"
    check "$n: a screen of its own refused beside the card's desktop as before (-ENODEV), taken with DPYSF_OVERCARD" $?
    pic screen; check "$n: the monitor shows it: the Amiga's own picture" $?
    ! pic console && ! dsk console; check "$n: Amiga+F2: the consoles on the card" $?
    pic again; check "$n: Amiga+F1: the screen again" $?
    dsk desk; check "$n: Left Amiga+N: the desktop on the card" $?
    pic front; check "$n: Left Amiga+N: the screen again" $?
    dsk size; check "$n: another size for the desktop while the screen was in front: the desktop is shown" $?
    dsk closed; check "$n: closed: the desktop" $?
    [ "$2" != 68020 ] || grep -a -E -q 'dpytest: ptrcount [1-9]' "$L"
    check "$n: the mouse moved on the screen: its pointer is on the desktop's picture afterwards" $?
    python3 -c "
from PIL import Image
im = Image.open('$OUT/$n-intro.png').convert('RGB')     # (its logo's green edge; the bars and the stars move)
exit(sum(n for n, (r, g, b) in im.getcolors(1 << 24) if g > 180 and r < 90 and b < 110) < 1000)" &&
        grep -a -q '^zintro: screen 320x256' "$L"; check "$n: zintro over an 800 x 600 desktop's card" $?
    ! pic killed && ! dsk killed; check "$n: the display server killed under a screen: the consoles on the card" $?
    [ "$2" = 68020 ] || grep -a -q '^mmu: memory protection on' "$L"; check "$n: the machine meant" $?
}

panic_run() {
    local n=panic B=$OUT/build-panic
    build "$B" "DIWV=0x38 DIAG=-DSTACK_TEST"
    cat >"$OUT/$n-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send crash idle\r
sleep 6
shot panic
EOS
    emu $n "$B"
    local p=$(pix "$OUT/$n-panic.png" 0.9 0.9)
    grep -a -q 'kernel panic' "$OUT/$n-serial.txt" && near "$p" 800
    check "panic: the panic screen on the card: dark red ($p) behind white text" $?
}

mmu_run() {
    local n=mmu B=$OUT/build
    [ -f "$B/zenix.hdf" ] || build "$B" "DIWV=0x38"
    cat >"$OUT/$n-script.txt" <<'EOS'
wait zenix:/# 180
send dmesg | grep -E '^(mmu|card)'; echo a-end\r
wait a-end 30
send : > /tmp/c1; dpytest -f /tmp/c1 > /tmp/d1.log 2>&1 &\r
sleep 12
send printf 'win A 300 120 4\ncard\n' >> /tmp/c1\r
sleep 6
shot desk
send printf 'quit\n' >> /tmp/c1; sleep 4; cat /tmp/d1.log; echo mmu-end-$((40+2))\r
wait mmu-end-42 40
EOS
    emu $n "$B" "cpu=68030;fast_memory=4096"
    local L=$OUT/$n-serial.txt c=$(pix "$OUT/$n-desk.png" 0.75 0.75)
    grep -a -q '^mmu: memory protection on' "$L" && grep -a -q '^card: driver picasso2 loaded' "$L" &&
        grep -a -q '^dpytest: card 0 800x600x8 flags 5' "$L" && near "$c" 344
    check "mmu: a 68030 with full memory protection: the desktop drawn on the card by the confined display server ($c)" $?
}

scale_run() {
    local n=scale L B=$OUT/build
    [ -f "$B/zenix.hdf" ] || build "$B" "DIWV=0x38"
    cat >"$OUT/$n-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send screenprefs -y console-card 1024x768; echo rc=$?; termtest size; dmesg | grep 'card: the consoles' | tail -1; echo a-end\r
wait a-end 40
sleep 3
shot con816
send clear; screenprefs -y console-cell 16x32; echo rc=$?; termtest size; ls /bin | head -20; echo b-end\r
wait b-end 40
sleep 3
shot con1632
send screenprefs -y console-cell 8x8; echo rc=$?; termtest size; echo c-end\r
wait c-end 40
send screenprefs console-cell 16x16; echo rc=$?; termtest size; echo d-end\r
wait d-end 40
send screenprefs -l | grep -E '^console-(cell|card) '; screenprefs -q; echo e-end\r
wait e-end 40
send screenprefs -y console-cell auto; echo rc=$?; termtest size; screenprefs -y console-cell 9x9; echo rc=$?; echo f-end\r
wait f-end 40
send : > /tmp/c1; dpytest -f /tmp/c1 > /tmp/d1.log 2>&1 &\r
sleep 10
send printf 'cardset 1024x768x8\nwin A 300 120 4\nwin B 200 100 9\ncard\nscale\nscalecheck B\nptrcount\n' >> /tmp/c1\r
sleep 8
shot desk1x
send printf 'scale 4\ncard\nscalecheck B\nptrcount\n' >> /tmp/c1; echo g-end\r
wait g-end 30
sleep 8
shot desk2x
send printf 'scale 3\nscalecheck B\npeek 1023 700\npeek 1022 700\nscale auto\nscale 8\nscale 5\n' >> /tmp/c1; echo h-end\r
wait h-end 30
sleep 8
send screenprefs -y desktop-scale 2; echo rc=$?; printf 'scale\nscalecheck B\n' >> /tmp/c1; echo i-end\r
wait i-end 30
sleep 4
send screenprefs -l | grep '^desktop-scale '; screenprefs -q; echo j-end\r
wait j-end 30
send screenprefs desktop-scale 1.5; echo rc=$?; printf 'scale\n' >> /tmp/c1; echo k-end\r
wait k-end 40
sleep 4
send printf 'quit\n' >> /tmp/c1; sleep 4; cat /tmp/d1.log; echo l-end\r
wait l-end 30
send screenprefs -s -y console-cell 16x32; screenprefs -s console-card 1024x768; screenprefs -s desktop-scale 2; grep -E '^(console|desktop)-(cell|card|scale)' /etc/screen; echo m-end\r
wait m-end 30
send reboot\r
wait zenix:/# 150
sleep 2
send dmesg | grep -E '^(card: the consoles|gfxcard)'; termtest size; echo n-end\r
wait n-end 30
send : > /tmp/c1; dpytest -f /tmp/c1 > /tmp/d2.log 2>&1 &\r
sleep 10
send printf 'card\nscale\nquit\n' >> /tmp/c1; sleep 6; cat /tmp/d2.log; dmesg | grep 'displayd: the desktop at scale'; echo scale-end-$((40+2))\r
wait scale-end-42 30
EOS
    emu $n "$B" "window_width=1024;window_height=768"      # (the headless output is 1280 x 720: the picture zoomed to fit)
    L=$OUT/$n-serial.txt
    sed -n '/console-card 1024x768; echo/,/^a-end/p' "$L" | grep -a -q 'termtest size: rows 48 columns 128' &&
        grep -a -q '^card: the consoles at 1024x768, 128x48 (8x16 cells)' "$L"
    check "scale: the consoles at 1024 x 768 with auto's cell: 8 x 16, 128 x 48" $?
    sed -n '/console-cell 16x32; echo/,/^b-end/p' "$L" | grep -a -q 'termtest size: rows 24 columns 64'
    check "scale: 16 x 32 cells live: 64 x 24" $?
    sed -n '/console-cell 8x8; echo/,/^c-end/p' "$L" | grep -a -q 'termtest size: rows 96 columns 128'
    check "scale: 8 x 8 cells live: 128 x 96 (D65's size)" $?
    sed -n '/console-cell 16x16; echo/,/^d-end/p' "$L" | grep -a -q 'not kept: back to the mode before' &&
        sed -n '/console-cell 16x16; echo/,/^d-end/p' "$L" | grep -a -q 'termtest size: rows 96 columns 128'
    check "scale: a cell left unanswered goes back by itself after 10 s" $?
    grep -a -q '^console-cell auto (8x16) 128x48$' "$L" && grep -a -q '^console-cell 8x8 128x96 [*]$' "$L" &&
        grep -a -q '^console-cell 16x32 64x24$' "$L" && grep -a -q '^console-card 1024x768 128x96 [*]$' "$L" &&
        grep -a -q '^console-card 800x600 100x75$' "$L" && grep -a -q 'screenprefs: video .*, cell 8x8, scale auto$' "$L"
    check "scale: screenprefs --list: the cells at the consoles' size (the driver's sums), the sizes at the cell in effect; -q" $?
    sed -n '/console-cell auto; echo/,/^f-end/p' "$L" | grep -a -q 'termtest size: rows 48 columns 128' &&
        sed -n '/console-cell auto; echo/,/^f-end/p' "$L" | grep -a -q '9x9: not understood here'
    check "scale: auto back (128 x 48); a cell that is not one refused" $?
    grep -a -q '^dpytest: cardset 0 1024x768x8 flags 5' "$L" &&
        grep -a -q '^dpytest: scale 0 q 2 auto 1 screen 1024x768 dpy_scale 2' "$L" &&
        grep -a -q '^dpytest: scalecheck B q 2 inside [0-9]*,[0-9]* card pixels 64 wrong 0 ' "$L"
    check "scale: the desktop at 1024 x 768, 1x (auto's choice there), a window's pens on the card" $?
    grep -a -q '^dpytest: scale 0 q 4 auto 0 screen 512x384 dpy_scale 4' "$L" &&
        grep -a -q '^dpytest: card 0 1024x768x8 flags 5 out 0x0 screen 512x384' "$L" &&
        grep -a -q '^dpytest: scalecheck B q 4 inside [0-9]*,[0-9]* card pixels 256 wrong 0 ' "$L"
    check "scale: 2x live: the program sees 512 x 384 and the scale (EV_SCREEN's y: dpy_scale 4 after a hello at 1x), DPY_CARD the card's 1024 x 768, every card pixel of the window's inside its pen" $?
    p1=$(grep -a '^dpytest: ptrcount ' "$L" | sed -n 1p | awk '{ print $3 }'); p2=$(grep -a '^dpytest: ptrcount ' "$L" | sed -n 2p | awk '{ print $3 }')
    [ -n "$p1" ] && [ "$p1" -gt 20 ] && [ "$p2" = $((4 * p1)) ]
    check "scale: the pointer drawn at the scale: $p1 of its pixels at 1x, $p2 (four times) at 2x" $?
    grep -a -q '^dpytest: peek 1023 700 00$' "$L" && grep -a -q '^dpytest: peek 1022 700 [0-9A-F][0-9A-F]$' "$L"
    check "scale: 1.5x leaves the card's last column (682 logical pixels cover 1023): pen 0 there (fb_strip)" $?
    grep -a -q '^dpytest: scale 0 q 3 auto 0 screen 682x512 dpy_scale 3' "$L" &&
        grep -a -q '^dpytest: scalecheck B q 3 inside [0-9]*,[0-9]* card pixels 144 wrong 0 ' "$L" &&
        grep -a -q '^dpytest: scale 0 q 2 auto 1 screen 1024x768' "$L" &&
        grep -a -q '^dpytest: scale -7 q 0' "$L" && grep -a -q '^dpytest: scale -22 q 0' "$L"
    check "scale: 1.5x (682 x 512), auto again (1x), 4x refused (under 320 x 200: -E2BIG), a scale that is not one (-EINVAL)" $?
    sed -n '/desktop-scale 2; echo/,/^i-end/p' "$L" | grep -a -q '^rc=0' &&
        grep -a -q '^desktop-scale 2 512x384 [*]$' "$L" && grep -a -q '^desktop-scale auto$' "$L" &&
        grep -a -q '^desktop-scale 1.5 682x512$' "$L" && grep -a -q 'screenprefs: video .*, scale 2$' "$L"
    check "scale: screenprefs desktop-scale 2 live, its --list lines and -q" $?
    sed -n '/desktop-scale 1.5; echo/,/^k-end/p' "$L" | grep -a -q 'not kept: back to the mode before' &&
        sed -n '/^l-end/q;p' "$L" | grep -a '^dpytest: scale ' | tail -1 | grep -a -q '^dpytest: scale 0 q 4 auto 0 screen 512x384'
    check "scale: a scale left unanswered goes back by itself after 10 s" $?
    grep -a -q '^console-cell 16x32$' "$L" && grep -a -q '^desktop-scale 2$' "$L" &&
        sed -n '/^m-end/,/^n-end/p' "$L" | grep -a -q '^card: the consoles at 1024x768, 64x24 (16x32 cells)' &&
        sed -n '/^m-end/,/^n-end/p' "$L" | grep -a -q '^gfxcard: .*the consoles at 1024x768, 64x24, 16x32 cells' &&
        sed -n '/^m-end/,/^n-end/p' "$L" | grep -a -q 'termtest size: rows 24 columns 64'
    check "scale: saved in /etc/screen; at the next boot gfxcard puts the consoles at 1024 x 768 in 16 x 32 cells" $?
    sed -n '/^n-end/,$p' "$L" | grep -a -q '^dpytest: scale 0 q 4 auto 0 screen 400x300 dpy_scale 4' &&
        sed -n '/^n-end/,$p' "$L" | grep -a -q 'displayd: the desktop at scale 4/2: 400x300'
    check "scale: and displayd starts the desktop (the card's 800 x 600) at the saved 2x: 400 x 300" $?
    for s in con816 con1632 desk1x desk2x; do
        [ -f "$OUT/$n-$s.png" ] || { echo "FAIL scale: no screenshot $s"; pass=0; }
    done
}

# D65 12.1: a login's screen. The daemon below types into the login screen (as rootfs/tests/dlogin.sh does) and says after
# each step how many display servers were started and how many of them took the card
login_run() {
    local n=login L B=$OUT/build-login
    build "$B" "DIWV=0x38"
    tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/displayd-zenith.zx" "$B/zenith.zx" >>"$B.log" 2>&1 ||
        { echo "FAIL build login:"; tail -15 "$B.log"; pass=0; return; }
    tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; pass=0; return; }
    e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >/dev/null 2>&1 ||
        { echo "FAIL login: the image could not be grown"; pass=0; return; }
    cat >"$OUT/$n-d.sh" <<'EOS'
# keys into the shown console, a word at a time
k() { gcontest keys "$@" < /dev/tty2 > /dev/null; sleep 1; }
n() { dmesg | grep -c "$1"; }
servers() { n 'svc: display: started'; }
# try SECONDS CONDITION ACTION: the action again every 20 s until the condition holds (keys sent before a screen was
# ready are lost: sent again)
try() {
    i=0
    while [ $i -lt $1 ] && ! eval "$2"; do
        [ $((i % 20)) = 0 ] && eval "$3"
        sleep 1; i=$((i+1))
    done
}
# the step's state said once the display server has nothing to do (its picture is drawn), then time for the screenshot
say() {
    a=x; b=y
    while [ "$a" != "$b" ]; do a=$b; sleep 3; b=$(ps | grep displayd | grep -v grep); done
    echo "zl-$1 servers=$(servers) card=$(n "displayd: the card's desktop") zdesk=$(pgrep -x zdesk | wc -l) zenith=$(pgrep -x zenith | wc -l)" > /dev/ttyS0
    k 60 e0; k 60 e0; k 60 e0; k 60 e0
}
who() { k 45 c5; k 24 a4 16 96 12 92 21 a1 14 94 44 c4; k 21 a1 12 92 33 b3 13 93 12 92 14 94; }
out() { k 66 40 c0 e6; k 4c cc 44 c4; }
try 60 '[ $(servers) = 1 ]' :
say greeter
try 60 'pgrep -x zdesk > /dev/null' 'who; k 44 c4'
say desk
try 60 '[ $(servers) = 3 ]' out
say back
echo 'desktop-card off' >> /etc/screen
pkill -x dlogin
try 60 '[ $(servers) = 4 ]' :
say greeter2
try 60 'pgrep -x zenith > /dev/null' 'who; k 42 c2 4f cf 44 c4'
say zenith
try 60 '[ $(servers) = 6 ]' out
say back2
dmesg | grep -E 'dlogin:|displayd:|zenith:|svc: display' > /dev/ttyS0
echo zl-end > /dev/ttyS0
exit 0
EOS
    debugfs -w -R "write $OUT/$n-d.sh /root/zl.sh" "$B/zenix.hdf" >/dev/null 2>&1
    { cat <<'EOS'
wait zenix:/# 180
send screenprefs -l | grep '^zdesk'; screenprefs zdesk-card off; echo rc-a=$?; screenprefs -s zdesk-card off; echo rc-b=$?; grep '^zdesk-card' /etc/screen; screenprefs -l | grep '^zdesk'; screenprefs -q; echo p-end-$((40+2))\r
wait p-end-42 30
send passwd guest\r
wait New password 30
send secret\r
wait Again 30
send secret\r
wait password for guest changed 60
send echo login graphical >> /etc/console; echo 'zl 0 /bin/sh /root/zl.sh' >> /etc/daemons; sync; reboot\r
EOS
      for s in greeter desk back greeter2 zenith back2; do printf 'wait zl-%s 300\nshot %s\n' "$s " "$s"; done
      echo 'wait zl-end 60'; } >"$OUT/$n-script.txt"
    ZENIX_FSUAE_SET="$CARD;cpu=68020;fast_memory=4096;zorro_iii_memory=16384" ZENIX_BUILD="$B" \
        python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/$n.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=900 timeout -k 20 1100 python3 tools/shot.py "$OUT/$n.fs-uae" "$OUT/$n-script.txt" "$OUT/$n" \
        >/dev/null 2>&1
    L=$OUT/$n-serial.txt
    tr -d '\r' < "$OUT/$n.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
    sed '/^p-end-42/q' "$L" > "$OUT/$n-prefs.txt"
    grep -a -q '^zdesk-card auto [*]$' "$OUT/$n-prefs.txt" && grep -a -q '^rc-a=2$' "$OUT/$n-prefs.txt" &&
        grep -a -q '^rc-b=0$' "$OUT/$n-prefs.txt" && grep -a -q '^zdesk-card off$' "$OUT/$n-prefs.txt" &&
        grep -a -q '^zdesk-card off [*]$' "$OUT/$n-prefs.txt" && grep -a -q '^screenprefs: video.*, zdesk-card off$' "$OUT/$n-prefs.txt"
    check "login: screenprefs zdesk-card: listed, refused without -s (it counts from the next start), saved in /etc/screen" $?
    st() { grep -a -m1 "^zl-$1 " "$L"; }
    is() { [ "$(st "$1")" = "zl-$1 $2" ]; got=$?; check "login: $3 ($(st "$1"))" $got; }
    is greeter "servers=1 card=1 zdesk=0 zenith=0" "the login screen on the card"
    is desk "servers=2 card=1 zdesk=1 zenith=0" "zdesk-card off: guest's zdesk on the chipset, by a display server of its own"
    is back "servers=3 card=2 zdesk=0 zenith=0" "Log out: the login screen on the card again"
    is greeter2 "servers=4 card=2 zdesk=0 zenith=0" "desktop-card off: the login screen on the chipset"
    is zenith "servers=5 card=3 zdesk=0 zenith=1" "guest's Zenith session takes the card all the same"
    is back2 "servers=6 card=3 zdesk=0 zenith=0" "Log out: the login screen on the chipset again"
    for s in greeter desk back greeter2 zenith back2; do
        [ -f "$OUT/$n-$s.png" ] || { echo "FAIL login: no screenshot $s"; pass=0; }
    done
}

zenith_run() {
    local n=zenith L B=$OUT/build-zenith
    build "$B" "DIWV=0x38"
    tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/displayd-zenith.zx" "$B/ztgallery.zx" "$B/zenith.zx" >>"$B.log" 2>&1 ||
        { echo "FAIL build zenith:"; tail -15 "$B.log"; pass=0; return; }
    tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; pass=0; return; }
    e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >/dev/null 2>&1 ||
        { echo "FAIL zenith: the image could not be grown"; pass=0; return; }
    # the session's script (tools/zsession-test.sh's keys): Daylight dumped, the Zenith menu's Theme sub-menu to
    # Undercity, dumped, Log out
    cat >"$OUT/$n-s.txt" <<'EOS'
session
gallery
shown 3
sleep 300
moveto 760 560
dump /root/zc/DEPTH-1.raw
sleep 800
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
# (at 8 bits on this 14 MHz 68020 the session draws its panel and desktop again some 10 s after a switch)
sleep 3000
moveto 760 560
dump /root/zc/DEPTH-2.raw
sleep 800
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
EOS
    sed 's/DEPTH/d16/' "$OUT/$n-s.txt" > "$OUT/$n-s16.txt"
    sed 's/DEPTH/d8/; s/^key 0x4D$/KEEP/' "$OUT/$n-s.txt" | awk '/^KEEP$/{k++; if (k <= 3) print "key 0x4D"; next} 1' \
        > "$OUT/$n-s8.txt"                      # (the 8-bit run starts in Undercity and goes back to Daylight)
    printf 'theme daylight\n' > "$OUT/$n-settings"
    {
        echo "mkdir /.config"; echo "mkdir /.config/zenith"; echo "write $OUT/$n-settings /.config/zenith/settings"
        echo "mkdir /root/zc"
        echo "write $OUT/$n-s16.txt /root/zc/s16.txt"; echo "write $OUT/$n-s8.txt /root/zc/s8.txt"
        echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    } | debugfs -w -f - "$B/zenix.hdf" >/dev/null 2>&1
    cat >"$OUT/$n-script.txt" <<'EOS'
wait zenix:/# 180
sleep 2
send ztgallery -s /root/zc/s16.txt\r
wait ztgallery: dump /root/zc/d16-1.raw 900
sleep 3
shot daylight-16
wait ztgallery: dump /root/zc/d16-2.raw 600
sleep 3
shot undercity-16
wait zenith: leaving 300
sleep 8
send screenprefs -s desktop-card 800x600x8; echo z-a-$((40+2))\r
wait z-a-42 30
send ztgallery -s /root/zc/s8.txt\r
wait ztgallery: dump /root/zc/d8-1.raw 900
sleep 3
shot undercity-8
wait ztgallery: dump /root/zc/d8-2.raw 600
sleep 3
shot daylight-8
wait zenith: leaving 300
sleep 8
send sync; dmesg | grep -E 'displayd: the card'; echo zenith-end-$((40+2))\r
wait zenith-end-42 30
EOS
    ZENIX_FSUAE_SET="$CARD;cpu=${ZENITH_CPU:-68020};fast_memory=4096;zorro_iii_memory=16384" ZENIX_BUILD="$B" \
        python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/$n.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=2400 timeout -k 20 2600 python3 tools/shot.py "$OUT/$n.fs-uae" "$OUT/$n-script.txt" "$OUT/$n" \
        >/dev/null 2>&1
    L=$OUT/$n-serial.txt
    tr -d '\r' < "$OUT/$n.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
    grep -a -q "displayd: the card's desktop 800x600, 16 bits, at 0x700000, 1600 bytes a row" "$L" &&
        grep -a -q "displayd: the card's desktop 800x600, 8 bits, at 0x700000, 800 bytes a row" "$L"
    check "zenith: displayd-zenith took the Picasso II's deepest picture (800 x 600 x 16) by itself, then 8 bits as saved" $?
    sed '/z-a-42/q' "$L" > "$OUT/$n-serial-16.txt"; sed -n '/z-a-42/,$p' "$L" > "$OUT/$n-serial-8.txt"   # (each run's own)
    for d in d16-1:2p d16-2:2p d8-1:1 d8-2:1; do
        local f=${d%%:*} b=${d#*:} r
        debugfs -R "dump /root/zc/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
        r=$(python3 tools/zsmodel.py check "$OUT/$n-serial-${f:1:${#f}-3}.txt" "/root/zc/$f.raw" "$OUT/$f.raw" display/zt/themes 800 600 "$b" \
            --png "$OUT/$n-$f.png")
        echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 zenith: the session on the emulated card's memory ($f): /"
        case "$r" in PASS*) ;; *) pass=0;; esac
    done
    for s in daylight-16 undercity-16 undercity-8 daylight-8; do
        [ -f "$OUT/$n-$s.png" ] || { echo "FAIL zenith: no screenshot $s"; pass=0; }
    done
    # what the chip shows (its mode, the hidden DAC, the 256 colours): FS-UAE's screenshot against the card's memory
    # read through the same format (16 bits widened, 8 bits through the palette, the DAC's 6 bits a gun)
    for d in d16-1:2p:daylight-16 d16-2:2p:undercity-16 d8-1:1:undercity-8 d8-2:1:daylight-8; do
        IFS=: read -r f b s <<<"$d"
        python3 - "$OUT/$f.raw" "$b" "$OUT/$n-$s.png" "display/zt/themes/${s%-*}" <<'EOP'
import sys
import numpy as np
from PIL import Image
sys.path.insert(0, 'tools')
import ztmodel as zm
raw, bpp, shot, th = sys.argv[1:5]
got = zm.load_dump(raw, 800, 600, bpp)
if bpp == '1':
    got = zm.pal8(zm.Theme(th).pens())[got]
im = np.asarray(Image.open(shot).convert('RGB')).astype(np.int64)
lit = (im.max(axis=2) > 8).nonzero()
y0, x0 = lit[0].min(), lit[1].min()
scr = im[y0:y0 + 600, x0:x0 + 800]
if scr.shape[:2] != (600, 800):
    print('FAIL zenith: the screenshot %s is not the picture at true size' % shot)
    sys.exit(1)
want = np.stack([got >> 16 & 255, got >> 8 & 255, got & 255], axis=2)
near = (np.abs(scr - want) <= 8).all(axis=2)
near[540:, 720:] = True                         # (the pointer)
near[:32, 700:] = True                          # (the clock)
k = near.mean()
print('%s zenith: FS-UAE shows the card\'s memory in %s (%.2f %% of the pixels within 8 a gun)' %
      ('PASS' if k > 0.99 else 'FAIL', shot.rsplit('-', 2)[-2] + '-' + shot.rsplit('-', 1)[-1][:-4], 100 * k))
sys.exit(0 if k > 0.99 else 1)
EOP
        [ $? = 0 ] || pass=0
    done
    if [ -n "$ZT_SHOTS" ]; then mkdir -p "$ZT_SHOTS" && cp "$OUT"/$n-*.png "$ZT_SHOTS/"; fi
}

for s in ${*:-card panic mmu glass glass030 scale zenith login}; do
    case $s in
    card) card_run ;;
    panic) panic_run ;;
    mmu) mmu_run ;;
    glass) glass_run glass 68020 ;;
    glass030) glass_run glass030 68030 ;;
    scale) scale_run ;;
    zenith) zenith_run ;;
    login) login_run ;;
    *) echo "card-test: unknown part $s"; exit 2 ;;
    esac
done
exit $((1 - pass))
