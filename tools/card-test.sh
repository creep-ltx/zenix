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
#  scale: DESIGN D66 (docs/d66-ui-scaling.md 9): at 1024 x 768 the consoles' cells (auto 8 x 16: 128 x 48; 16 x 32 and
#         8 x 8 live; one unanswered going back; CARD_GEOM through screenprefs --list), the desktop's scale (1x, 2x:
#         512 x 384 with every card pixel of a window's inside its pen, 1.5x, auto, a scale too big refused, screenprefs'
#         command and its keep test), saved and applied at the next boot (gfxcard's cell, displayd's scale); screenshots
# usage: tools/card-test.sh [card] [panic] [mmu] [scale]     (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-card-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-card.XXXXXX")}; mkdir -p "$OUT"
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
CARD="graphics_card=picasso-ii+;graphics_card_memory=2048;window_width=800;window_height=600;zoom=auto"

build() {       # build DIR [make variables]
    rm -rf "$1"
    make -s -j8 BUILD="$1" $2 "$1/zenix.adf" "$1/zenix.hdf" >"$1.log" 2>&1 ||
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
    for s in cons con2 cons640 desk deskcon desk2 desk1024 killed chip; do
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
    k=$(pix "$OUT/$n-killed.png" 0.75 0.75)
    grep -a -q 'display: console 1 given back by pid' "$L" && ! near "$k" 344
    check "card: the display server killed while shown: the consoles' picture back at once ($k)" $?
    ! grep -a -q 'displayd: RTG screen' "$L"
    check "card: no D43 record and no AmigaOS screen in play" $?
    sed -n '/console-card off; echo/,/^card-end-42/p' "$L" | grep -a -q 'termtest size: rows 32 columns 80' &&
        grep -a -q '^card: the consoles back on the chipset' "$L"
    check "card: console-card off: the chipset's console (80 x 32), the monitor switch to the Amiga" $?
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
sleep 2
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

for s in ${*:-card panic mmu scale}; do
    case $s in
    card) card_run ;;
    panic) panic_run ;;
    mmu) mmu_run ;;
    scale) scale_run ;;
    *) echo "card-test: unknown part $s"; exit 2 ;;
    esac
done
exit $((1 - pass))
