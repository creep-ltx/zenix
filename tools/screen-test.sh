#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Screens of their own (DESIGN D55, docs/d55-screens.md) in FS-UAE through the cage rig (tools/shot.py), on the stock
# A1200 with 4 MB of fast RAM (a test build with DIWV=0x38). dpytest (docs/man/dpytest.txt) reads its commands from a
# file the shell appends to; its screen commands open a screen (two pictures of interleaved planes in one chip RAM
# region of its own), change it, and the screenshots are checked pixel by pixel (tools/screen-test.py):
#  - CON_VBLANK: 100 frames against the E-clock (PAL: 50 a second), a wait for a far count ends after 100 ms
#  - a lores 4-plane screen: dpytest's blocks in its palette; a Copper list of a colour a line (a red ramp in colour 0,
#    lines 0-31); the same colours changed in place (SS_COLOURS: green), a WAIT's place refused; a base colour in place
#  - SS_PLANES: the second picture; a Copper list that mirrors the lower half (pointers at a line, a negative modulo)
#  - ten bad lists, each refused with its instruction's index (-1: the fetch outside the memory), among them colours
#    late on a line before pointers at the next, and a plane offset near 2^31; a plane stride past the memory
#  - the planes' memfree refused while shown; Left Amiga+N: the desktop as it was; again: the screen; Amiga+F2 and
#    Amiga+F1: the screen again
#  - closed: the desktop as it was; memory that is not the client's region refused
#  - the fetch measured (a line's bytes): lores and hires at the 64-bit fetch; an interlaced screen on the
#    non-interlaced desktop, then the desktop as it was (COP1LC handed back)
#  - a second client's window, a screen, its program killed: the desktop at once (GEV_GONE), the chip RAM back
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-screen-serial}
OUT=${ZENIX_OUT:-$(mktemp -d /tmp/zenix-screen.XXXXXX)}; mkdir -p "$OUT"
B=$OUT/build
trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
{
cat <<'EOS'
wait zenix:/# 120
sleep 1
send screenprefs -y console font zenix-8x8; echo pin""ned\r
wait pinned 30
send termtest columns\r
sleep 5
shot columns
send q
sleep 2
send d() { echo "$*" >> /tmp/c; }; e() { echo "$*" >> /tmp/c2; }; : > /tmp/c; : > /tmp/c2\r
sleep 1
send dpytest -f /tmp/c &\r
wait dpytest: open 60
sleep 2
send d win A 200 80 4\r
sleep 3
shot desk
send d vblank 100\r
wait dpytest: vblank 60
send d scr 320 256 4 0 300\r
wait dpytest: scr 30
sleep 2
shot blocks
send d scrcop group6; sleep 2; echo grp6-$((40+2))\r
wait grp6-42 30
shot grp6
send d scrcop group13; sleep 2; echo grp13-$((40+2))\r
wait grp13-42 30
shot grp13
send d scrcol 13; sleep 2; echo grpc-$((40+2))\r
wait grpc-42 30
shot grpc
send d scrcop group7; d scrcop group15\r
wait dpytest: scrcop group15 30
send d scrcop bars\r
wait dpytest: scrcop bars 30
sleep 2
shot bars
send d scrcol\r
wait dpytest: scrcol 30
send d scrpal 9 FF0000\r
wait dpytest: scrpal 30
sleep 2
shot green
send d scrpal 9 FF88EE\r
wait dpytest: scrpal 30
send d scrplanes 1\r
wait dpytest: scrplanes 30
sleep 2
shot pic1
send d scrplanes 0\r
send d scrcop mirror\r
wait dpytest: scrcop mirror 30
sleep 2
shot mirror
send d scrcopp 1; sleep 2; echo copp-$((40+2))\r
wait copp-42 30
shot copp1
send d scrcopp 0; d scrcopp 1; d scrcopp 0; sleep 2; echo copq-$((40+2))\r
wait copq-42 30
shot copp0
send d scrtwo 1; echo two-$((40+2))\r
wait two-42 60
send sleep 1; echo twp-$((40+2))\r
wait twp-42 30
shot two1
send d scrtwo 0\r
wait dpytest: scrtwo 0 60
send d scrcopt\r
wait dpytest: scrcopt 60
send d scrcop mirror\r
send sleep 1; echo copm-$((40+2))\r
wait copm-42 30
send d scrcop bad1\r
send d scrcop bad2\r
send d scrcop bad3\r
send d scrcop bad4\r
send d scrcop bad5\r
send d scrcop bad6\r
send d scrcop bad7\r
send d scrcop bad8\r
send d scrcop bad9\r
send d scrcop bad10\r
wait dpytest: scrcop bad10 30
send d scrfree\r
wait dpytest: scrfree 30
sleep 1
send gcontest keys 66 36 b6 e6\r
sleep 3
shot behind
send gcontest keys 66 36 b6 e6\r
sleep 3
shot again
send (sleep 4; gcontest keys 66 50 d0 e6) & gcontest keys 66 51 d1 e6\r
sleep 10
shot console
send d scrclose\r
wait dpytest: scrclose 30
sleep 2
shot closed
send d scrnotmine\r
wait dpytest: scrnotmine 30
send d scrbig\r
wait dpytest: scrbig 30
send d scrclose\r
wait dpytest: scrclose 30
send d scr 320 256 1 0 0 fetch\r
wait dpytest: scr 30
sleep 2
shot fetch
send d scrclose\r
wait dpytest: scrclose 30
send d scr 640 256 1 0 0 fetch\r
wait dpytest: scr 30
sleep 2
shot fetchh
send d scrclose\r
wait dpytest: scrclose 30
send d scr 320 512 4 1 0\r
wait dpytest: scr 30
sleep 2
shot lace
send d scrclose\r
wait dpytest: scrclose 30
sleep 2
shot unlace
send d scr 320 256 4 256 0\r
wait dpytest: scr 30
send d sprites 0\r
wait dpytest: sprites 0 30
send sleep 2; echo spr0-$((40+2))\r
wait spr0-42 30
shot spr0
send d sprites 1\r
wait dpytest: sprites 1 30
send sleep 2; echo spr1-$((40+2))\r
wait spr1-42 30
shot spr1
send d sprites bad\r
wait dpytest: sprbad 30
send d scrclose\r
wait dpytest: scrclose 30
send sleep 2; echo unspr-$((40+2))\r
wait unspr-42 30
shot unspr
send d scr 320 256 4 264 0\r
wait dpytest: scr 30
send d sprites 0 1\r
wait dpytest: sprites 0 30
send d sprites 0 2\r
wait dpytest: sprites 0 30
send sleep 2; echo spr2-$((40+2))\r
wait spr2-42 30
shot spr2
send d scrclose\r
wait dpytest: scrclose 30
send d scr 320 256 4 0 0\r
wait dpytest: scr 30
send d sprites 0\r
wait dpytest: sprites 0 30
send d scrclose\r
wait dpytest: scrclose 30
send dpytest -f /tmp/c2 &\r
sleep 4
send e win B 160 64 9\r
sleep 3
send e mem\r
sleep 2
send d scr 320 256 4 0 0\r
wait dpytest: scr 30
sleep 2
shot killme
send d joyset 15\r
wait dpytest: joyset 30
send e joyget behind\r
wait dpytest: joy behind 30
send d joyget front\r
wait dpytest: joy front 30
send gcontest keys 66 51 d1 e6; sleep 3; echo joyget away >> /tmp/c; sleep 2; gcontest keys 66 50 d0 e6; sleep 1; echo away-$((40+2))\r
wait away-42 40
send d joyget back\r
wait dpytest: joy back 30
send kill -9 $(pgrep dpytest | head -1); sleep 1; echo killed-$((40+2))\r
wait killed-42 30
sleep 3
shot killed
send e wm\r
send e focus B; sleep 1; echo focus-$((40+2))\r
wait focus-42 30
send e joyget window\r
wait dpytest: joy window 30
send e mem\r
sleep 2
send e quit\r
sleep 3
send echo scr-end-$((40+2))\r
wait scr-end-42 30
EOS
} > "$OUT/script.txt"
if [ -z "$SCR_RECHECK" ]; then
    tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" >"$OUT/build.log" 2>&1 ||
        { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
    ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "${DPY_CONF:-fsuae/a1200-020-fast.fs-uae}" "$OUT/run.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=600 timeout -k 20 900 python3 tools/shot.py "$OUT/run.fs-uae" "$OUT/script.txt" "$OUT/s" >/dev/null 2>&1
fi
L=$OUT/serial.txt; tr -d '\r' < "$OUT/s.serial.log" > "$L"
for s in columns desk blocks grp6 grp13 grpc bars green pic1 mirror copp1 copp0 behind again console closed fetch fetchh lace unlace spr0 spr1 unspr spr2 killme killed; do
    [ -f "$OUT/s-$s.png" ] || { echo "FAIL no screenshot $s (see $OUT/s.serial.log)"; exit 1; }
done
python3 tools/colour-test.py columns "$OUT/s-columns.png" > "$OUT/geom"; rc=$?; check "the text console's geometry ($(head -1 "$OUT/geom"))" $rc
T() { python3 tools/screen-test.py "$1" "$OUT/s-$2.png" "$OUT/geom" "${@:3}"; }
same() { python3 tools/dpy-test.py same "$OUT/s-$1.png" "$OUT/s-$2.png" "$OUT/geom" -x 0,0,640,4; }
v=$(grep -ao -m1 'dpytest: vblank.*' "$L"); read -r _ _ fr _ ticks _ _ far ftk _ <<< "$v"
[ "$fr" = 100 ] && [ "$ticks" -ge 1390000 ] && [ "$ticks" -le 1450000 ] && [ "$far" = 1 ] && [ "$ftk" -ge 60000 ] && [ "$ftk" -le 80000 ]
check "CON_VBLANK: 100 frames in $ticks E-clock ticks (2 s at 50 a second: 1,418,758), a far count given up after $ftk (90-100 ms: the 100 Hz tick)" $?
grep -aq 'dpytest: scr [0-9][0-9]*$' "$L"; rc=$?; check "DPY_SCREEN: a lores 4-plane screen opened, the answer a frame's count ($(grep -ao -m1 'dpytest: scr [0-9-]*' "$L"))" $rc
T blocks blocks 320 4 0 > "$OUT/q1"; rc=$?; check "... its blocks in its palette ($(cat "$OUT/q1"))" $rc
T bars bars r > "$OUT/q2"; rc=$?; check "a Copper list: a red ramp in colour 0 a line ($(cat "$OUT/q2"))" $rc
T blocks bars 320 4 0 32 255 > "$OUT/q2b"; rc=$?; check "... colour 0 its own again from line 32 ($(cat "$OUT/q2b"))" $rc
T bars green g > "$OUT/q3"; grep -aq 'dpytest: scrcol 1 too-many 1' "$L"
rc=$?; check "SS_COLOURS: the ramp green in place (the WAITs passed over); one colour too many refused ($(cat "$OUT/q3"))" $rc
T px green 320 60,48,FF0000 20,48,88DD11 > "$OUT/q3b"
rc=$?; check "SS_PALETTE: colour 9 red in place, its neighbour as it was ($(cat "$OUT/q3b"))" $rc
T blocks pic1 320 4 1 > "$OUT/q4"; rc=$?; check "SS_PLANES: the second picture ($(cat "$OUT/q4"))" $rc
T mirror mirror > "$OUT/q5"; T blocks mirror 320 4 0 0 127 >> "$OUT/q5"; rc=$?; check "a mirror: pointers at line 128, a negative modulo ($(tr '\n' ' ' < "$OUT/q5"))" $rc
want="bad1:1 bad2:1 bad3:-1 bad4:1 bad5:2 bad6:31 bad7:0 bad8:-1 bad9:4 bad10:1"
got=""; for b in bad1 bad2 bad3 bad4 bad5 bad6 bad7 bad8 bad9 bad10; do
    got="$got $b:$(grep -a -m1 "dpytest: scrcop $b refused at" "$L" | awk '{print $NF}')"; done
[ "$(echo $got)" = "$want" ]; rc=$?; check "ten bad lists refused with their index ($(echo $got))" $rc
grep -aq 'dpytest: scrfree -16' "$L"; check "the planes' memfree refused while the screen shows them (-EBUSY)" $?
same desk behind > "$OUT/q6"; rc=$?; check "Left Amiga+N: the desktop as it was ($(cat "$OUT/q6"))" $rc
T blocks again 320 4 0 32 127 > "$OUT/q7"; rc=$?; check "Left Amiga+N again: the screen ($(cat "$OUT/q7"))" $rc
T blocks console 320 4 0 32 127 > "$OUT/q8"; rc=$?; check "Amiga+F2, Amiga+F1: the screen again ($(cat "$OUT/q8"))" $rc
same desk closed > "$OUT/q9"; rc=$?; check "DPY_SCR_CLOSE: the desktop as it was ($(cat "$OUT/q9"))" $rc
grep -aq 'dpytest: scrnotmine -22' "$L"; check "planes that are not a region of the client's refused (-EINVAL)" $?
grep -aq 'dpytest: scrbig -22' "$L"; check "a plane stride past the memory refused (-EINVAL: no 32-bit sum wraps)" $?
T fetch fetch 320 > "$OUT/q10"; rc=$?; check "the fetch, lores at 64 bits: every line starts where it should ($(cat "$OUT/q10"))" $rc
T fetch fetchh 640 > "$OUT/q11"; rc=$?; check "... hires ($(cat "$OUT/q11"))" $rc
DPY_LINES=256 T blocks lace 320 4 0 0 0 > /dev/null; same desk unlace > "$OUT/q12"
rc=$?; check "an interlaced screen over the hires desktop, then the desktop as it was ($(cat "$OUT/q12"))" $rc
spr() {     # spr SHOT SET N: the N first sprites of the set in their colours (left, right), and the picture just beside them
    local k x y p=; for ((k = 0; k < $3; k++)); do
        if [ "$2" = 0 ]; then x=$((16 + 36 * k)) y=$((200 + 4 * k)); else x=$((300 - 39 * k)) y=$((100 + 10 * k)); fi
        p="$p $((x + 4)),$((y + 8)),$(spal $((17 + k / 2 * 4))) $((x + 12)),$((y + 8)),$(spal $((18 + k / 2 * 4)))"
        p="$p $((x + 1)),$((y + 1)),$(spal $((17 + k / 2 * 4))) $((x + 14)),$((y + 14)),$(spal $((18 + k / 2 * 4)))"
        [ "$3" = 1 ] && continue        # (the scrolling screen's picture is another)
        p="$p $((x - 2)),$((y + 8)),$(pen $((x - 2)) $((y + 8)) $2) $((x + 17)),$((y + 8)),$(pen $((x + 17)) $((y + 8)) $2)"
    done
    T px "$1" 320 $p; }
spal() { printf '%02X%02X%02X' $((($1 * 7 & 15) * 17)) $((($1 * 11 + 5 & 15) * 17)) $((($1 * 13 + 9 & 15) * 17)); }
pen() { spal $((($1 / 40 + $2 / 32 * 8 + $3) % 16)); }
# a band's pointers alone (D139 15): the mirrored half from the other picture and back, the upper half as it was
copp() { local x y p=; for x in 20 100 220 300; do for y in 8 60 120; do p="$p $x,$y,$(pen $x $y ${3:-0})"; done
    for y in 136 180 250; do p="$p $x,$y,$(pen $x $((255 - y)) $2)"; done; done; T px "$1" 320 $p; }
copp copp1 1 > "$OUT/q21"; rc=$?; copp copp0 0 > "$OUT/q22"; [ $((rc + $?)) = 0 ] && [ "$(grep -ac 'dpytest: scrcopp 1 no 1 1 1 1' "$L")" = 4 ]
check "SS_COPPLANES: a band to the other picture and back; four bad ones refused ($(cat "$OUT/q21" "$OUT/q22" | tr '\n' ' '))" $?
copp two1 1 1 > "$OUT/q23" && t=$(grep -ao 'dpytest: scrtwo . ok 1 us [0-9]*' "$L" | sed 's/.* //' | sort -n | tail -n 1) && [ "${t:-99999}" -lt 12000 ] &&
    [ "$(grep -ac 'dpytest: scrtwo . ok 1' "$L")" = 2 ]
check "SS_PLANES and SS_COPPLANES in one frame: shown together, the second at once (${t:-?} us, emulated; $(cat "$OUT/q23"))" $?
grep -aq 'dpytest: scrcopt 290 instructions bad 0' "$L"; check "$(grep -ao 'scrcopt .*' "$L" | head -n 1) (emulated)" $?
# colours written together (D139 7): the picture above, on and below the line they change at, and its own colours again
grp() {     # grp SHOT N KIND: N colours from line 10 (KIND 24, 12: their upper halves, c: scrcol's), y 9 and 60 the palette's
    local j v p=; for ((j = 0; j < $2; j++)); do
        if [ $3 = c ]; then v=$((0x204060 + j * 0x0D0905)); else v=$(((0x10 + 8 * j) << 16 | (0xF1 - 9 * j) << 8 | (3 * j + 5))); fi
        [ $3 != 24 ] && v=$(((v & 0xF0F0F0) | (v & 0xF0F0F0) >> 4))
        [ $j -lt 8 ] && p="$p $((40 * j + 3)),10,$(printf %06X $v)~$(spal $j) $((40 * j + 20)),8,$(spal $j) $((40 * j + 20)),28,$(printf %06X $v)"
        [ $j -ge 8 ] && p="$p $((40 * (j - 8) + 20)),36,$(printf %06X $v) $((40 * (j - 8) + 20)),60,$(spal $j)"
    done
    T px "$1" 320 $p; }
grp grp6 6 24 > "$OUT/q18"; rc=$?; check "six 24-bit colours at one line's start, there from its first pixel on ($(cat "$OUT/q18"))" $rc
grp grp13 13 12 > "$OUT/q19"; rc=$?; check "CO_COLOUR12: thirteen ($(cat "$OUT/q19"))" $rc
grp grpc 13 c > "$OUT/q20"; grep -aq 'dpytest: scrcol n 1' "$L" && [ $rc = 0 ]; r1=$?; rc=$?
[ $r1 = 0 ] && ! grep -q 'e\.g\.' "$OUT/q20"; check "... SS_COLOURS sets them in place ($(cat "$OUT/q20"))" $?
got="$(grep -ao 'scrcop group[0-9]* [a-z]*' "$L" | grep ' ok\| refused' | awk '{print $2 ":" $3}' | tr '\n' ' ')"
[ "$got" = "group6:ok group13:ok group7:refused group15:refused " ]; check "seven and fifteen do not fit: refused ($got)" $?
spr spr0 0 8 > "$OUT/q14"; rc=$?; check "DPYSF_SPRITES, SS_SPRITES: eight sprites at their places in colours 17-30 on a 4-plane screen ($(cat "$OUT/q14"))" $rc
spr spr1 1 8 > "$OUT/q15"; T blocks spr1 320 4 1 0 90 >> "$OUT/q15"; rc=$?
[ $rc = 0 ] && ! grep -q 'e\.g\.' "$OUT/q15"; rc=$?; check "SS_PLANES with a table: the other picture and the other eight ($(tr '\n' ' ' < "$OUT/q15"))" $rc
grep -aq 'dpytest: sprbad -22 -22 -22 -22 a2 -22' "$L"; check "wrong places refused ($(grep -ao -m1 'dpytest: sprbad.*' "$L"))" $?
same desk unspr > "$OUT/q16"; rc=$?; check "... closed: the desktop as it was, no sprite left ($(cat "$OUT/q16"))" $rc
[ "$(grep -ao 'dpytest: sprites 0 [-0-9]*' "$L" | awk '{print $NF}' | tr '\n' ' ')" = "0 0 -22 -22 " ]; r1=$?
spr spr2 0 1 > "$OUT/q17"; r2=$?; [ $r1 = 0 ] && [ $r2 = 0 ]
check "DPYSF_SCROLL on AGA: sprite 0 shows, sprite 1 (its time is the planes') refused; without the flag none ($(cat "$OUT/q17"))" $?
T blocks killme 320 4 0 > "$OUT/q13"; rc=$?; check "a screen in front of a second client's window ($(cat "$OUT/q13"))" $rc
grep -aq 'displayd: a screen.s program ended' "$L"; r1=$?
python3 tools/screen-test.py blocks "$OUT/s-killed.png" "$OUT/geom" 320 4 0 > /dev/null; r2=$?
[ $r1 = 0 ] && [ $r2 != 0 ]; check "its program killed: displayd told at once (GEV_GONE), the screen off the glass" $?
c0=$(grep -ao 'dpytest: mem chip [0-9]*' "$L" | sed -n 1p | awk '{print $4}'); c1=$(grep -ao 'dpytest: mem chip [0-9]*' "$L" | sed -n 2p | awk '{print $4}')
[ -n "$c0" ] && [ -n "$c1" ] && [ "$c1" -ge "$c0" ]; check "... its chip RAM back: $c0 KB free before its screen, $c1 KB after it was killed" $?
j=$(grep -ao 'dpytest: joy [a-z]* [-0-9]*' "$L" | awk '{ printf "%s:%s ", $3, $4 }')
[ "$j" = "behind:0 front:21 back:21 window:21 " ] && grep -aq 'dpytest: joy back 21 (before 0)' "$L"
check "DPY_JOY: the joystick for the screen in front, then for the window with the keyboard; 0 for others and while another console shows ($j)" $?
grep -ao "dpytest: mem .*" "$L" | sed 's/^/  /'
exit $((1 - pass))
