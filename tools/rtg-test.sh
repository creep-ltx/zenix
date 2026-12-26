#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The desktop on a graphics card's screen (DESIGN D43, docs/d43-rtg.md 10) in FS-UAE through the cage rig, on an A1200
# (68EC020) with 8 MB of fast RAM. No Picasso96 runs in the tests, so `dpytest -fb` makes a pretend card in fast RAM
# and writes its record into the boot's hardware table as `zenixboot RTG` does; the display server it starts takes
# the card exactly as it would take zenixboot's. The card's pixels are read back (`dpytest peek`) and compared:
#  - the hello: the card's size, 16 pens (depth 4); displayd's log names the card
#  - every pixel shown (none left as the card's fill), the desktop's colour, two windows, B over A, A's title
#  - moved, raised, hidden and shown, scrolled, closed: as dpy-test.sh checks on the chipset, on the card
#  - the pointer drawn at the middle, and after the mouse moved (CON_INPUT) at its new place, the old place clean
#  - DPY_MODE answers DPYM_RTG and changes nothing
#  - the chipset's screen one colour while the card has the desktop (a screenshot); text again at the end
#  - the record cleared when its server ended: the next desktop is the chipset's
# Two setups: 32 (800 x 600, A8R8G8B8) and 16 (1024 x 768, R5G6B5).
# A third setup, pi (D63): the Pi's own picture on a pretend Pi (pi_run below); D66's auto cell and 2x desktop there.
# usage: tools/rtg-test.sh [32] [16] [pi]     (ZENIX_SERIAL, ZENIX_BUILD, ZENIX_OUT as the other tests; ZENIX_ZENITH=1)
# RTG_CONF=machine.fs-uae (and RTG_SET=fs-uae settings) runs 32 and 16 on another machine: e.g. the matrix 68060 with
# RTG_SET=uae_fpu_model=68060, memory protection on (the pretend card goes through the kernel, SYS_drv DRV_TESTFB)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-rtg-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-rtg.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
# ZENIX_ZENITH=1 (DESIGN D70): the same checks with Zenith's display server (displayd-zenith through its drop-in): the
# classic program's pens drawn into the deep screen must give the card the same pixels
if [ -n "$ZENIX_ZENITH" ]; then
    make -s BUILD="$B" "$B/displayd-zenith.zx" >>"$OUT/build.log" 2>&1 && tools/zenith-install.sh "$B/zenix.hdf" "$B" ||
        { echo "FAIL displayd-zenith onto the image"; exit 1; }
    echo "(with displayd-zenith)"
fi

# the card's bytes for a 12-bit colour: 4 bytes A8R8G8B8, 2 bytes R5G6B5 (as dpytest peek prints them)
hexof() {
    python3 -c 'import sys
v, b = int(sys.argv[1], 16), int(sys.argv[2]); r, g, bl = ((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17
print("00%02X%02X%02X" % (r, g, bl) if b == 4 else "%04X" % ((r >> 3) << 11 | (g >> 2) << 5 | bl >> 3))' "$1" "$2"
}

run() {         # run NAME W H BYTES
    local n=$1 w=$2 h=$3 b=$4 L
    cat >"$OUT/$n-script.txt" <<EOS
wait zenix:/# 120
sleep 1
send dpytest -fb ${w}x${h}x$b\r
wait dpytest: open 60
sleep 2
send peek $((w - 1)) $((h - 1))\r
send peek 0 0\r
send win A 200 80 4\r
sleep 2
send win B 160 64 9\r
sleep 2
send info A\r
send info B\r
send peek 120 72\r
send peek 210 60\r
send peek 400 200\r
send peek 100 20\r
send peek $((w / 2)) $((h / 2))\r
send peek $((w / 2 + 1)) $((h / 2 + 2))\r
send mode\r
send mode lace\r
send mem\r
sleep 2
shot native
send mset 100 0 100 0 50\r
send mouse 10 5\r
sleep 2
send peek $((w / 2)) $((h / 2))\r
send peek $((w / 2 + 10)) $((h / 2 + 5))\r
send peek $((w / 2 + 11)) $((h / 2 + 7))\r
send win C 100 40 5 900 700\r
sleep 2
send info C\r
send close C\r
sleep 1
send wm\r
send move A 100 100\r
sleep 2
send peek 210 60\r
send peek 30 20\r
send peek 250 150\r
send peek 120 72\r
send peek 150 102\r
send raise A\r
sleep 2
send peek 150 102\r
send peek 250 150\r
send lower A\r
sleep 1
send raise A\r
sleep 1
send hide A\r
sleep 1
send show A\r
sleep 2
send peek 150 102\r
send peek 250 150\r
send peek 120 72\r
send scroll A 16\r
sleep 2
send peek 250 185\r
send peek 250 150\r
send close B\r
sleep 2
send peek 120 72\r
send peek 250 150\r
send events\r
wait dpytest: events end 30
send quit\r
wait dpytest: quit 30
sleep 4
shot text
send dpytest\r
wait dpytest: open 60
sleep 2
send quit\r
wait dpytest: quit 30
sleep 4
send echo rtg-end-\$((40+2))\r
wait rtg-end-42 30
EOS
    ZENIX_FSUAE_SET="fast_memory=8192${RTG_SET:+;$RTG_SET}" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py \
        "${RTG_CONF:-fsuae/a1200-020-fast.fs-uae}" "$OUT/$n.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=400 timeout -k 20 700 python3 tools/shot.py "$OUT/$n.fs-uae" "$OUT/$n-script.txt" "$OUT/$n" \
        >/dev/null 2>&1
    L=$OUT/$n-serial.txt; tr -d '\r' < "$OUT/$n.serial.log" > "$L"
    pk() {      # pk X Y RGB12 [the Nth such peek, default the last]: the card's pixel at X, Y has that colour
        local got want
        want=$(hexof "$3" "$b")
        got=$(grep "dpytest: peek $1 $2 " "$L" | sed -n "${4:-\$}p" | awk '{ print $NF }')  # (the last word: a line the typing's echo ran into)
        [ "$got" = "$want" ] || { echo "  peek $1 $2: $got, wanted $want ($3)"; return 1; }
    }
    pks() {     # pks N X,Y,RGB ...: each peek, the Nth of its place
        local k=$1 ok=0; shift
        for a in "$@"; do IFS=, read -r x y c <<<"$a"; pk "$x" "$y" "$c" "$k" || ok=1; done
        return $ok
    }
    grep -q "dpytest: card ${w}x${h}x$b at " "$L" && grep -q "dpytest: open 0 screen ${w}x${h} depth 4" "$L"
    check "$n: dpytest's pretend card, and the hello: ${w} x ${h}, 16 pens" $?
    grep -q "displayd: RTG screen ${w}x${h}, format [0-9]*, $b bytes a pixel, at 0x[0-9a-f]*, $((w * b)) bytes a row (a test's pretend card)" "$L"
    check "$n: displayd takes the card from the hardware table" $?
    pk $((w - 1)) $((h - 1)) 344 && pk 0 0 344
    check "$n: every pixel shown: the desktop's colour in the corners (none left as the card's fill)" $?
    grep -q "dpytest: info A 23 16 200 80 24 28 1" "$L" && grep -q "dpytest: info B 39 28 160 64 40 40 1" "$L"
    check "$n: no window manager: the windows placed one below the other, as on the chipset" $?
    pks 1 120,72,D54 210,60,47B 400,200,344 100,20,BBC
    check "$n: two windows: B over A, A's uncovered part, the desktop, A's title (the pens' colours on the card)" $?
    pk $((w / 2)) $((h / 2)) 000 1 && pk $((w / 2 + 1)) $((h / 2 + 2)) FFF
    check "$n: the pointer's arrow at the middle (its outline black, its face white)" $?
    [ "$(grep -c "dpytest: mode 2 screen ${w}x${h}" "$L")" = 2 ]
    check "$n: DPY_MODE answers DPYM_RTG (2) and changes nothing" $?
    pk $((w / 2)) $((h / 2)) 344 2 && pk $((w / 2 + 10)) $((h / 2 + 5)) 000 && pk $((w / 2 + 11)) $((h / 2 + 7)) FFF
    check "$n: the mouse moved 10, 5 counts (D61: the card's own pixels, speed 100%, 0.9375 down): the pointer at its new place, the old place the desktop again" $?
    grep -o "dpytest: info C .*" "$L" | head -1 | awk -v w="$w" -v h="$h" '{ exit !($4 >= 0 && $5 >= 0 &&
        $8 + $6 <= w && $9 + $7 <= h && $6 == 100 && $7 == 40) }'
    r=$?; check "$n: a window asking for 900,700 opens wholly on the screen ($(grep -o 'dpytest: info C .*' "$L" | head -1))" $r   # (the status first: the message's $(...) would set $?)
    pks 2 210,60,344 && pks 1 30,20,344 250,150,47B && pks 2 120,72,D54 && pks 1 150,102,D54
    check "$n: A moved: its old place is the desktop, it is under B where they overlap" $?
    pks 2 150,102,BBC && pks 2 250,150,47B
    check "$n: A raised: in front of B" $?
    pks 3 150,102,BBC 250,150,47B 120,72,D54
    check "$n: lowered, raised, hidden, shown: A as it was" $?
    pks 1 250,185,EEE && pks 4 250,150,47B
    check "$n: scrolled 16 lines up (O_COPY), the freed lines filled" $?
    pks 4 120,72,344 && pks 5 250,150,47B
    check "$n: B closed: the desktop where it was" $?
    [ "$(grep -c '^ev 5 A ' "$L")" = 1 ] && [ "$(grep -c '^ev 5 B ' "$L")" = 1 ]
    r=$?; check "$n: smart refresh on the card: each program asked to draw once ($(grep -c '^ev 5 ' "$L") EV_EXPOSE)" $r   # (the status first: the message's $(...) would set $?)
    grep -q "display: console 1 given back" "$L"; check "$n: the last client gone: displayd ends, the console given back" $?
    grep -q "dpytest: open 0 screen 640x[0-9]* depth [34]" "$L"
    check "$n: the pretend card's record cleared with its server: the next desktop is the chipset's" $?
    for s in native text; do [ -f "$OUT/$n-$s.png" ] || { echo "FAIL $n: no screenshot $s"; pass=0; return; }; done
    python3 - "$OUT/$n-native.png" "$OUT/$n-text.png" <<'EOF'
import sys
from PIL import Image
def inner(im):           # the emulator's picture (the screenshot's black around it left out), inside its edges
    x0, y0, x1, y1 = im.getbbox()
    return im.crop((x0 + 16, y0 + 16, x1 - 16, y1 - 16))
a = Image.open(sys.argv[1]).convert("RGB")
box = inner(a)
cols = box.getcolors(1 << 20)
top = max(cols)[1]
ok = all(max(abs(c[i] - top[i]) for i in range(3)) <= 40 for n, c in cols) and abs(top[0] - 0x33) <= 40
t = inner(Image.open(sys.argv[2]).convert("RGB")).getcolors(1 << 20)
print("  the chipset's screen during the RTG desktop: %d colours, the main one %s; at the end %d colours" %
      (len(cols), top, len(t)))
sys.exit(0 if ok and len(t) > 1 else 1)
EOF
    check "$n: the chipset's screen one colour (the desktop's 344) while the card has the desktop; text again at the end" $?
    grep "dpytest: mem\|displayd: RTG" "$L" | head -3
}

# D63, D65 (docs/d63-pistorm-gfx.md 11, docs/d65-native-rtg.md 16): the Pi's VideoCore driver in the kernel on a pretend
# Pi (a kernel built with CARDTEST=1: dpytest -pi's record is taken as a Pi; an 800 x 600 HDMI, 4 MB of picture memory
# and the HVS's window made by the driver in kernel memory). Before the driver: the chipset's desktop. gfxcard loads it:
# the consoles become list C (0x860, their palette at 0x880, the C790's 0x2E8 kept at 0x801), 100 x 75; the desktop at
# its saved size in list A, Amiga+F2 swaps the register to the consoles' plane (never 0x2E8) and back, switched live to
# 8 bits (list B, the palette words) and 32 bits (the unity plane), a size too big refused, the fall-back unanswered,
# the consoles off (0x2E8, 80 x 32) and at 640 x 480 (80 x 60), pidisplay test through the driver, the next desktop on
# the saved size.
pi_run() {
    local n=pi L D PB=$OUT/build-pi
    rm -rf "$PB"                        # (a fresh image: the run writes /etc/screen)
    tools/seed-make.sh -s BUILD="$PB" DIWV=0x38 CARDTEST=1 "$PB/zenix.adf" "$PB/zenix.hdf" >"$OUT/build-pi.log" 2>&1 ||
        { echo "FAIL build (CARDTEST):"; grep -v 'RWX permissions' "$OUT/build-pi.log" | tail -15; pass=0; return; }
    cat >"$OUT/$n-script.txt" <<'EOS'
wait zenix:/# 120
sleep 1
send screenprefs -y console font zenix-8x8; echo pin""ned\r
wait pinned 30
send echo quit > /tmp/c0; dpytest -pi 800x600 -f /tmp/c0; echo a-end\r
wait a-end 60
send /sbin/gfxcard; echo rc=$?; termtest size\r
sleep 4
send pidisplay -d | head -1; printf 'dl 0x800\ndl 0x860\ndl 0x880\nquit\n' > /tmp/c0; dpytest -pi 800x600 -f /tmp/c0 > /tmp/d0.log 2>&1; cat /tmp/d0.log; echo b-end\r
wait b-end 60
send echo l1; screenprefs -l | grep -E '^(pi|desktop-card|console-card) '; screenprefs -q; echo l1-end\r
sleep 5
shot pi-cons
send screenprefs -s desktop-card 640x480x16; echo rc=$?; grep '^desktop-card' /etc/screen; echo s-end\r
wait s-end 30
send : > /tmp/c1; dpytest -pi 800x600 -f /tmp/c1 > /tmp/d1.log 2>&1 &\r
sleep 10
send printf 'win A 200 80 4\n' >> /tmp/c1\r
sleep 4
send printf 'card\nreg\ndl 0x840\npeek 120 72\npeek 0 0\npeek 639 479\n' >> /tmp/c1\r
sleep 3
send gcontest keys 66 51 d1 e6; sleep 2; echo reg >> /tmp/c1; sleep 2; gcontest keys 66 50 d0 e6; sleep 2; echo reg >> /tmp/c1; echo k-end\r
sleep 10
send echo l2; screenprefs -l | grep -E '^(pi|desktop-card) '; screenprefs -q; echo l2-end\r
sleep 4
send screenprefs -y desktop-card 800x600x8; echo rc=$?\r
sleep 4
send printf 'card\nreg\ndl 0x820\ndl 0x900\npeek 120 72\npeek 799 599\n' >> /tmp/c1\r
sleep 3
send screenprefs -y pi 800x600x32; echo rc=$?\r
sleep 4
send printf 'card\nreg\ndl 0x840\npeek 120 72\npeek 799 599\n' >> /tmp/c1\r
sleep 3
send screenprefs -y desktop-card 1000x700x16; echo rc=$?\r
sleep 3
send screenprefs desktop-card 640x480x8; echo rc=$?\r
sleep 16
send printf 'card\npeek 120 72\ncardset 800x600x8\nscale 4\nscalecheck A\nquit\n' >> /tmp/c1\r
sleep 6
send cat /tmp/d1.log; echo d1-end\r
wait d1-end 30
send pidisplay -d | head -1; echo d2-end\r
wait d2-end 30
send screenprefs -y console-card off; echo rc=$?; termtest size; pidisplay -d | head -1; echo c-end\r
wait c-end 30
send screenprefs -y console-card 640x480; echo rc=$?; termtest size; echo c2-end\r
wait c2-end 30
send pidisplay test 640x480x16; echo rc=$?; echo t-end\r
wait t-end 30
send pidisplay -d | head -1; pidisplay -d 0x860 | grep -E '^86[49] '; echo pi-end-$((40+2))\r
wait pi-end-42 60
shot pi-end
EOS
    ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$PB" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
        "$OUT/$n.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=500 timeout -k 20 800 python3 tools/shot.py "$OUT/$n.fs-uae" "$OUT/$n-script.txt" "$OUT/$n" \
        >/dev/null 2>&1
    L=$OUT/$n-serial.txt; tr -d '\r' < "$OUT/$n.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
    D=$OUT/$n-d1.txt; sed -n '/cat \/tmp\/d1.log/,/^d1-end/p' "$L" | grep -a '^dpytest: ' > "$D"
    nth() { grep -a "^dpytest: $1" "$D" | sed -n "${2}p" | grep .; }  # (no such line: status 1)
    grep -a -q '^dpytest: open 0 screen 640x256 depth 4' "$L"
    check "pi: no driver yet: a pretend Pi's desktop is the chipset's" $?
    grep -a -q 'card: VideoCore VI, HDMI 800x600, vc4-mem 4100 KB at .*the C790.s list 0x2e8 (a test.s pretend Pi)' "$L" &&
        grep -a -q 'card: the consoles at 800x600, 100x37 (8x16 cells)' "$L" && grep -a -q 'termtest size: rows 37 columns 100' "$L"
    check "pi: gfxcard loads the VideoCore driver; the consoles at 800 x 600, 100 x 37 (D66's auto: the HDMI shows the picture 1:1, 8 x 16 cells)" $?
    grep -a -q '^list 0x860 (the HDMI shows 0x860; the console.s 0x2e8)' "$L" && grep -a -q '^dpytest: dl 0x800 80000000 5a434f4e 000002e8 ' "$L"
    check "pi: the consoles' plane is shown (list C, 0x860); the C790's list 0x2E8 kept in the ZCON record" $?
    grep -a '^dpytest: dl 0x860 ' "$L" | head -1 | awk '{ ok = ($4 == "5200780d" && $7 == "02580320" && $8 == "02580320" &&
        $12 == "00000320") } END { exit !(NR && ok) }'
    r=$?; check "pi: list C's words: 8 bits through the scaler, 800 x 600, 800 bytes a row ($(grep -a '^dpytest: dl 0x860 ' "$L" | head -1))" $r
    grep -a -q '^dpytest: dl 0x880 ff000000 ffcc2222 ff22bb22 ffbbbb22 ff4455ee ffbb33bb ff22bbbb ffbbbbbb' "$L"
    check "pi: the consoles' palette words are the console's 16 colours" $?
    sed -n '/^l1$/,/^l1-end$/p' "$L" > "$OUT/pi-l1.txt"
    grep -q '^console-card 800x600 100x37 [*]$' "$OUT/pi-l1.txt" && grep -q '^desktop-card 800x600x8 (next start) [*]$' "$OUT/pi-l1.txt" &&
        grep -q '^pi 800x600x32 (next start)$' "$OUT/pi-l1.txt" && ! grep -q '1024x768' "$OUT/pi-l1.txt" &&
        grep -q ', console-card 800x600, desktop-card 800x600x8, pi 800x600x8, cell auto, scale auto$' "$OUT/pi-l1.txt"
    check "pi: screenprefs --list: the consoles' sizes, the desktop's (its default marked), D63's pi lines; -q's card lines" $?
    grep -a -q '^desktop-card 640x480x16$' "$L"
    check "pi: -s desktop-card writes /etc/screen's line" $?
    nth 'open ' 1 | grep -q 'screen 640x480 depth 4' && grep -a -q 'displayd: the card.s desktop 640x480, 16 bits' "$L"
    check "pi: the desktop starts on the saved size, the driver's picture" $?
    nth 'card ' 1 | grep -q '^dpytest: card 0 640x480x16 flags 7 out 800x600 screen 640x480$' && nth reg 1 | grep -q 'reg 0x840$'
    check "pi: DPY_CARD's GET (live, the Pi's, a driver's), list B shown (the lists take turns; the first test's desktop had A)" $?
    nth 'dl 0x840' 1 | awk '{ ok = ($4 == "51005804" && $6 == "4000fff0" && $7 == "02580320" && $8 == "01e00280" &&
        $12 == "00000500") } END { exit !(NR && ok) }'
    r=$?; check "pi: the list's words: 16 bits scaled, 800 x 600 out, 640 x 480 in, 1280 bytes a row ($(nth 'dl 0x840' 1))" $r
    nth 'peek 120 72' 1 | grep -q ' B743$' && nth 'peek 0 0' 1 | grep -q ' 2832$' && nth 'peek 639 479' 1 | grep -q ' 2832$'
    check "pi: the pens' colours at 16 bits: window A, the desktop's corners" $?
    nth reg 2 | grep -q 'reg 0x860$' && nth reg 3 | grep -q 'reg 0x840$'
    check "pi: Amiga+F2 swaps to the consoles' plane (0x860, not the C790's 0x2E8), Amiga+F1 back to the desktop's" $?
    sed -n '/^l2$/,/^l2-end$/p' "$L" > "$OUT/pi-l2.txt"
    grep -q '^desktop-card 640x480x16 (live) [*]$' "$OUT/pi-l2.txt" && grep -q '^pi 640x480x16 (live) [*]$' "$OUT/pi-l2.txt" &&
        grep -q ', pi 640x480x16, cell auto, scale auto$' "$OUT/pi-l2.txt"
    check "pi: --list says live, the size in effect marked; -q ends with the pi line" $?
    nth 'card ' 2 | grep -q '^dpytest: card 0 800x600x8 flags 7 out 800x600 screen 800x600$' && nth reg 4 | grep -q 'reg 0x820$'
    check "pi: switched live to 800 x 600 x 8: the clients told, list A shown" $?
    nth 'dl 0x820' 1 | awk '{ ok = ($4 == "5200780d" && $7 == "02580320" && $8 == "02580320" && $12 == "00000320") } END { exit !(NR && ok) }'
    r=$?; check "pi: list A's words: 8 bits through the scaler ($(nth 'dl 0x820' 1))" $r
    nth 'dl 0x900' 1 | grep -q '^dpytest: dl 0x900 ff334444 ' && nth 'peek 120 72' 2 | grep -q ' 04$' &&
        nth 'peek 799 599' 1 | grep -q ' 00$'
    check "pi: 8 bits: the palette words are the pens' colours (CARD_PAL), the picture's bytes the pens" $?
    nth 'card ' 3 | grep -q '^dpytest: card 0 800x600x32 flags 7 out 800x600 screen 800x600$' && nth reg 5 | grep -q 'reg 0x840$' &&
        nth 'dl 0x840' 2 | awk '{ ok = ($4 == "4800d807" && $7 == "02580320" && $11 == "00000c80") } END { exit !(NR && ok) }' &&
        nth 'peek 120 72' 3 | grep -q ' BB774400$' && nth 'peek 799 599' 2 | grep -q ' 44443300$'
    check "pi: 32 bits at the HDMI's own size (the frozen pi word): the unity plane in list B, B, G, R, A in memory" $?
    grep -a -q '^screenprefs: 1000x700x16: not a picture this card takes' "$L"
    check "pi: a size taller than the HDMI refused" $?
    grep -a -q '^screenprefs: desktop-card: not kept: back to the mode before' "$L" && nth 'card ' 4 | grep -q 'card 0 800x600x32 ' &&
        nth 'peek 120 72' 4 | grep -q ' BB774400$'
    check "pi: the fall-back: 640 x 480 x 8 unanswered for 10 s goes back to 800 x 600 x 32 by itself" $?
    sed -n '/pidisplay -d | head -1; echo d2-end/,/^d2-end/p' "$L" | grep -a -q '^list 0x860 '
    check "pi: the desktop ended: the consoles' plane shown again" $?
    sed -n '/console-card off; echo/,/^c-end/p' "$L" | grep -a -q 'termtest size: rows 32 columns 80' &&
        sed -n '/console-card off; echo/,/^c-end/p' "$L" | grep -a -q '^list 0x2e8 ' &&
        sed -n '/console-card 640x480; echo/,/^c2-end/p' "$L" | grep -a -q 'termtest size: rows 30 columns 80'
    check "pi: the consoles off (the chipset's 80 x 32, the HDMI on the C790's 0x2E8) and on the card at 640 x 480 (80 x 30), live" $?
    grep -a -q '^dpytest: scale 0 q 4 auto 0 screen 400x300 dpy_scale 4' "$D" &&
        grep -a -q '^dpytest: scalecheck A q 4 inside [0-9]*,[0-9]* card pixels 256 wrong 0 ' "$D"
    check "pi: D66: the desktop at 2x on the Pi's picture: the program sees 400 x 300, every card pixel of a window's inside its pen" $?
    grep -a -q 'pidisplay: 640x480, 16 bits on the HDMI for 5 seconds (the kernel.s card driver)' "$L" &&
        grep -a -q 'pidisplay: the HDMI shows the consoles again' "$L"
    check "pi: pidisplay test goes through the kernel's driver" $?
    sed -n '/pidisplay -d 0x860/,/^pi-end-42/p' "$L" | grep -a -q '^list 0x860 ' &&
        sed -n '/pidisplay -d 0x860/,/^pi-end-42/p' "$L" | grep -a -q '^864 01e00280' &&
        sed -n '/pidisplay -d 0x860/,/^pi-end-42/p' "$L" | grep -a -q '^869 c0002200'
    check "pi: after the test picture the consoles' plane again, at 640 x 480, its palette pointer the consoles' (0x880)" $?
    grep -a 'card: \|displayd: the card' "$L" | head -6
}

for s in ${*:-32 16 pi}; do
    case $s in
    32) run 32 800 600 4 ;;
    16) run 16 1024 768 2 ;;
    pi) pi_run ;;
    *) echo "rtg-test: unknown setup $s"; exit 2 ;;
    esac
done
exit $((1 - pass))
