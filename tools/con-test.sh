#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The remote control's console ops in FS-UAE (DESIGN D24 6.1-6.3, step 3), on the stock A1200 (3 planes; `termtest
# depth` switches to 4, 2 and 1 for the same checks): termtest conops (CON_READ's grid and header against what it
# drew, the change counter, short buffers, the errors, a console never used is ENXIO twice, CON_LINE's pens and
# palette, root only), termtest rawkeys (raw key codes through CON_INPUT give tools/kbd-test.sh's bytes for the same
# key positions; Tab and Shift+Tab (ESC [ Z); modifiers and a repeating key released at the end of a call; refused codes; Amiga+F2 and back),
# termtest text (text through CON_INPUT, raw and cooked, a full queue), and the same text typed on the serial line
# (termtest readline, readraw) giving the very same bytes. DESIGN D28: termtest erase (cooked Backspace by
# character and column: a Swedish letter, a wide character, stray bytes, an accent) and sh's line editor by characters.
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
OUT=${ZENIX_OUT:-/tmp/zenix-con}; mkdir -p $OUT
PARTS=" ${*:-con serial} "              # tools/con-test.sh [con] [serial]: the ops, the serial port switched off (a boot each)
pass=1
if [ "${PARTS#* con }" != "$PARTS" ]; then
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
# the checks are for 80 x 32 cells, and the Unicode font on demand is zenix-8x8's from the boot on (D133: 7 x 7 is the default)
{ debugfs -R "cat /etc/screen" $BD/zenix.hdf 2>/dev/null; echo "console-font zenix-8x8"; } > $OUT/screen-conf
debugfs -w -R "rm /etc/screen" $BD/zenix.hdf >/dev/null 2>&1
debugfs -w -R "write $OUT/screen-conf /etc/screen" $BD/zenix.hdf >/dev/null 2>&1
debugfs -w -R "sif /etc/screen uid 0" $BD/zenix.hdf >/dev/null 2>&1; debugfs -w -R "sif /etc/screen gid 0" $BD/zenix.hdf >/dev/null 2>&1
ZENIX_BUILD=$BD tools/run-test.sh fsuae/a1200-020.fs-uae 900 tools/tests/con-test.txt > $OUT/serial.log 2>&1
L=$OUT/serial.log
tr -d '\r' < $L | grep -a '^FAIL' && pass=0
for t in conops utf8 rawkeys text erase; do
    n=$(tr -d '\r' < $L | grep -ac "^$t: 0 failed")
    want=1; [ $t = conops ] && want=4; [ $t = utf8 ] && want=2   # utf8 at 8 and 16 colours (the stock default and AGA), conops at all four
    if [ "$n" = $want ]; then echo "PASS termtest $t ($want run(s), every check passed)"; else echo "FAIL termtest $t: $n of $want runs passed"; pass=0; fi
done
lines=$(tr -d '\r' < $L | grep -a '^line:' | sort | uniq -c | awk '{ print $1 " " $2 }')
raws=$(tr -d '\r' < $L | grep -a '^raw:' | sort | uniq -c | awk '{ print $1 " " $2 }')
if [ "$lines" = "2 line:61580a" ]; then echo "PASS the text path and the serial path give the same cooked line (abc BS BS X CR: aX)"; else echo "FAIL cooked lines: $lines"; pass=0; fi
if [ "$raws" = "2 raw:616203630d" ]; then echo "PASS the text path and the serial path give the same raw bytes (Ctrl-C a byte, CR kept)"; else echo "FAIL raw bytes: $raws"; pass=0; fi
# DESIGN D28: sh's line editor by characters: a pasted box line and A-grave (0x80 a UTF-8 byte, never Del) taken out
# by two Backspaces; the cursor left over a Swedish letter and a b, then c typed between
hx=$(tr -d '\r' < $L | grep -a '^00000000 ' | awk '{ $1 = ""; sub(/  *\|.*/, ""); print }' | tr -s ' ' | sed 's/^ //')
if echo "$hx" | grep -qx '71 7a 0a'; then echo "PASS sh: Backspace takes whole characters (a pasted box line, A-grave's 0x80)"; else echo "FAIL sh Backspace: $hx"; pass=0; fi
n=$(tr -d '\r' < $L | grep -ac '^ghost-abc-def$')
if [ "$n" = 2 ]; then echo "PASS sh: the grey suggestion from history, taken with Right"; else echo "FAIL sh suggestion: ghost-abc-def $n times"; pass=0; fi
if echo "$hx" | grep -qx '61 62 20 78 63 64 0a'; then echo "PASS sh: Ctrl, Alt and Shift with the arrows (a word left, nothing typed from the codes)"; else echo "FAIL sh modifier arrows: $hx"; pass=0; fi
if echo "$hx" | grep -qx '61 63 62 c3 a5 0a'; then echo "PASS sh: the cursor moves by characters (left over a Swedish letter)"; else echo "FAIL sh cursor: $hx"; pass=0; fi
# audit OS-5: without fast RAM the Unicode font comes when a character first needs it: its 10 KB taken then (13 KB
# measured: with the scrollback's high rows that line takes), a plain line before it took nothing
uf=$(tr -d '\r' < $L | grep -ao '^ufont-lazy:[-0-9]*:[-0-9]*:end' | head -1)
d1=$(echo "$uf" | cut -d: -f2) d0=$(echo "$uf" | cut -d: -f3)
if [ -n "$d1" ] && [ "$d1" -ge 9 ] && [ "$d1" -le 15 ] && [ "${d0:-9}" -ge -1 ] && [ "${d0:-9}" -le 1 ]; then
    echo "PASS the Unicode font loaded at the first character above U+00FF (${d1} KB then, ${d0} before)"
else echo "FAIL the Unicode font on demand: $uf"; pass=0; fi
grep -aq 'con-test-done' $L || { echo "FAIL the script did not reach its end"; pass=0; }
fi
if [ "${PARTS#* serial }" != "$PARTS" ]; then
# DESIGN D131, audit CON-11: the serial port switched off as a keyboard, by /etc/console at the start (what was sent
# before init read it is dropped too: the autologin's shell never sees it), by conmirror input off|on later. The
# serial line cannot switch it on again, so /etc/profile does, after a while
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
{ debugfs -R "cat /etc/console" $BD/zenix.hdf 2>/dev/null; echo "serial-input off"; } > $OUT/console-conf
printf 'sleep 20\necho in-pro""file\nsleep 60\nconmirror input on\necho input-""on\n' > $OUT/profile    # (long sleeps: fast mode)
for f in console-conf:console profile:profile; do
    debugfs -w -R "rm /etc/${f#*:}" $BD/zenix.hdf >/dev/null 2>&1
    debugfs -w -R "write $OUT/${f%:*} /etc/${f#*:}" $BD/zenix.hdf >/dev/null 2>&1
    debugfs -w -R "sif /etc/${f#*:} uid 0" $BD/zenix.hdf >/dev/null 2>&1
    debugfs -w -R "sif /etc/${f#*:} gid 0" $BD/zenix.hdf >/dev/null 2>&1
done
ZENIX_BUILD=$BD tools/run-test.sh fsuae/a1200-020-fast.fs-uae 300 tools/tests/serialin-test.txt > $OUT/serialin.log 2>&1
S=$OUT/serialin.log
if grep -aqx 'typed-1' $S && grep -aqx 'typed-2' $S && grep -aqx 'usage-2' $S; then echo "PASS the serial port as a keyboard: on again it types"; else echo "FAIL serial input on: $(tail -3 $S)"; pass=0; fi
# (ghost0, sent before init read the setting, may be echoed on the console, also its end alone when the port came up in
# the middle of the line; it must never reach the shell, whose output comes after the greeting)
if tr -d '\r' < $S | sed -n '/Type help/,$p' | grep -aq '^ghost0$' || grep -aq 'ghost[1-4]' $S; then echo "FAIL serial input off: something was typed: $(grep -a ghost $S | head -2)"; pass=0; else echo "PASS serial input off: nothing sent before init, at the login or after conmirror input off was typed, 0x1d 2 switched no console"; fi
grep -aq '^FAIL' $S && { grep -a '^FAIL' $S; pass=0; }
fi
exit $((1 - pass))
