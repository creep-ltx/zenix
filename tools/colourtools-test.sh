#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DESIGN D64, colour across the system, on the console of the A1200 with fast RAM (16 colours) in FS-UAE through the
# cage rig (tools/shot.py: nothing on the desktop):
#  - on the PC: user/zcolors.h (the names and defaults) and rootfs/etc/colors (their list) say the same
#  - on the console (a terminal: D14's auto is on), the raw bytes on the serial port between markers: diff in colour by
#    default, none with NO_COLOR=1 or --color=never; the shell's help in colour, none with NO_COLOR; ZENIX_COLORS
#    changing diff's added lines
#  - screenshots for the partner (and for the eye: nothing compares them): man ls (two pages), less with grep's and
#    diff's colours, diff -u, zpkg (lists, an error), dmesg, help, and edit with a C file, a shell script, Lua and a
#    Makefile. ZENIX_SHOTS=DIR copies them there.
# The escape bytes with --color=always and none into a file: cmds-test (diff against GNU) and cmds2-test (conv.sh).
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
OUT=${ZENIX_OUT:-$(mktemp -d /tmp/zenix-colourtools.XXXXXX)}; mkdir -p "$OUT"
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-colourtools-serial}
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }

# the one list: every ZC_ macro's "name", "value" is a "#name value" line of /etc/colors, and no other line is
a=$(sed -n 's/^#define ZC_[A-Z]* *"\([a-z]*\)", "\([0-9;]*\)".*/\1 \2/p' user/zcolors.h | sort)
b=$(sed -n 's/^#\([a-z]*\) \([0-9;]*\)$/\1 \2/p' rootfs/etc/colors | sort)
[ -n "$a" ] && [ "$a" = "$b" ]; got=$?; check "user/zcolors.h and rootfs/etc/colors list the same $(echo "$a" | wc -l) names and defaults" $got

make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1 || { echo "build failed"; exit 1; }
# the files edit shows (written into the image's /tmp)
S=$OUT/src; mkdir -p $S
cat > $S/demo.c <<'EOF'
/* a comment
 * over lines */
#include <stdio.h>
#define N 42
static const char *name = "zenix\n";
int main(int argc, char **argv)
{
    int n = 0x1F + N;               // a line comment
    for (int i = 0; i < argc; i++) printf("%s %c\n", argv[i], 'x');
    if (n > 3.5) return 1;
    return 0;
}
EOF
cat > $S/demo.sh <<'EOF'
#!/bin/sh
# count the lines of each file
for f in "$@"; do
    n=$(wc -l < "$f")
    if [ $n -gt 10 ]; then echo "$f: long ($n)"; else echo 'short'; fi
done
exit 0
EOF
cat > $S/demo.lua <<'EOF'
-- a game's start
--[[ a long comment
   over two lines ]]
local z = require "zenix"
local function score(n)
  if n == nil then return 0 end
  return n * 10 + 0.5
end
print([[a long string]], score(4), 'done')
EOF
cat > $S/Makefile <<'EOF'
# build the demo
CC := gcc
CFLAGS = -O2 -Wall
OBJS = demo.o util.o
ifeq ($(DEBUG),1)
CFLAGS += -g
endif
demo: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^   # link
clean:
	rm -f demo $(OBJS)
EOF
for f in demo.c demo.sh demo.lua Makefile; do debugfs -w -R "write $S/$f /tmp/$f" $BD/zenix.hdf >/dev/null 2>&1; done
debugfs -R "stat /tmp/Makefile" $BD/zenix.hdf 2>/dev/null | grep -q 'Size: ' || { echo "FAIL: the edit files are not in the image"; exit 1; }

cat > "$OUT/script.txt" <<'EOF'
wait zenix:/# 120
sleep 1
send printf 'a\\nb\\nc\\n' > /tmp/d1; printf 'a\\nB\\nc\\nd\\n' > /tmp/d2; clear\r
sleep 2
send echo M-$((1+1)); diff /tmp/d1 /tmp/d2; echo M-$((2+1)); NO_COLOR=1 diff /tmp/d1 /tmp/d2; echo M-$((3+1)); diff --color=never /tmp/d1 /tmp/d2; echo M-$((4+1)); help; echo M-$((5+1)); NO_COLOR=1 sh -c help; echo M-$((6+1)); ZENIX_COLORS=added=7 diff /tmp/d1 /tmp/d2; echo M-$((7+1))\r
wait M-8 30
sleep 1
send clear; help; echo W-$((0+1))\r
wait W-1 30
sleep 1
shot help
send man ls\r
sleep 6
shot man
send \x20
sleep 3
shot man2
send q
sleep 2
send clear; diff -u /tests/conv.sh /tmp/demo.sh | head -n 28; echo W-$((1+1))\r
wait W-2 30
sleep 1
shot diff
send diff --color=always /tmp/d1 /tmp/d2 > /tmp/dd; grep --color=always -n 'color' /tests/conv.sh > /tmp/gg; ls --color=always -l / > /tmp/ll; cat /tmp/dd /tmp/ll /tmp/gg | less\r
sleep 6
shot less
send q
sleep 2
send clear; zpkg -Q --color=always | head -n 8; zpkg -Qi zpkg | head -n 3; zpkg -Q nothere; zpkg -Qu; echo W-$((2+1))\r
wait W-3 120
sleep 1
shot zpkg
send clear; dmesg --color=always | tail -n 28; echo W-$((3+1))\r
wait W-4 30
sleep 1
shot dmesg
send edit /tmp/demo.c\r
sleep 5
shot edit-c
send \x11
sleep 2
send edit /tmp/demo.sh\r
sleep 5
shot edit-sh
send \x11
sleep 2
send edit /tmp/demo.lua\r
sleep 5
shot edit-lua
send \x11
sleep 2
send edit /tmp/Makefile\r
sleep 5
shot edit-make
send \x11
sleep 2
send echo colourtools-done\r
sleep 2
EOF
ZENIX_BUILD="$BD" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/c.fs-uae" || exit 1
ZOOMOUT=${ZOOMOUT:-1} SHOT_LIMIT=480 timeout -k 20 600 python3 tools/shot.py "$OUT/c.fs-uae" "$OUT/script.txt" "$OUT/c" >/dev/null 2>&1
L=$OUT/c.serial.log
grep -aq 'colourtools-done' "$L"; check "the script reached its end" $?
# the raw bytes between the markers (the commands typed were M-$((n+1)): only the output says M-n)
python3 - "$L" <<'PY'; check "the console's bytes: colour by default, none with NO_COLOR or --color=never, help in colour, ZENIX_COLORS" $?
import re, sys
t = open(sys.argv[1], "rb").read().replace(b"\r", b"")
def part(a, b):
    m = re.search(rb"\nM-%d\n(.*?)\nM-%d\n" % (a, b), t, re.S)
    return m.group(1) if m else None
want = {2: ("diff", True), 3: ("NO_COLOR diff", False), 4: ("diff --color=never", False), 5: ("help", True),
        6: ("NO_COLOR sh -c help", False)}
ok = True
for a, (what, colour) in want.items():
    p = part(a, a + 1)
    if p is None: print(f"  {what}: no output between M-{a} and M-{a + 1}"); ok = False; continue
    has = b"\x1b[" in p
    print(f"  {what}: {'colour' if has else 'none'}")
    ok &= has == colour
p = part(5, 6)
ok &= p is not None and b"\x1b[01;33mBuiltins:\x1b[m" in p
p = part(2, 3)
ok &= p is not None and b"\x1b[31m< b\x1b[0m" in p and b"\x1b[32m> B\x1b[0m" in p
p = part(7, 8)
ok &= p is not None and b"\x1b[7m> B\x1b[0m" in p
sys.exit(0 if ok else 1)
PY
n=0
for s in help man man2 diff less zpkg dmesg edit-c edit-sh edit-lua edit-make; do
    [ -f "$OUT/c-$s.png" ] && n=$((n + 1)) || echo "  no screenshot $s"
done
[ $n = 11 ]; check "11 screenshots taken ($OUT/c-*.png)" $?
if [ -n "$ZENIX_SHOTS" ]; then mkdir -p "$ZENIX_SHOTS"; cp "$OUT"/c-*.png "$ZENIX_SHOTS/"; fi
exit $((1 - pass))
